"""Exports awkward values from every kind of database in every form, through the program itself, and reads the files back."""
import csv
import json
import os
import re
import sqlite3
import subprocess
import sys
import tempfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import duck
import lab

FORMS = ("csv", "tsv", "json", "jsonl", "md", "sql", "xlsx", "parquet")
LONG = 9223372036854775807
TEXTS = ["plain", "comma, \"quote\"\nand a new line", "Ünï çødé 😀 'one' \\ back\ttab", "", None, "=1+1", " spaces ", "null"]
TABLE = "files_lab"
# Its password follows other rules, so it does not come from the stand-in for the keyring.
SQLSERVER = f'host = "127.0.0.1"\nport = "{lab.SERVERS["ms25"][0]}"\ndatabase = "bloodql_test"\nuser = "sa"\nencryption = "required"\npassword_from = "printf {lab.STRONG}"\n'
failed = 0


def check(name, title, good, about=""):
    global failed
    failed += 0 if good else 1
    print(f"{name} {'pass' if good else 'FAIL'} {title}{'' if good else ': ' + str(about)[:900]}", flush=True)


def quoted(text, slashes=False):
    if text is None:
        return "null"
    return "'" + (text.replace("\\", "\\\\") if slashes else text).replace("'", "''") + "'"


def server(name, sql):
    """Sends SQL to one of the lab's servers through its own client."""
    if name == "sqlserver":
        done = lab.sqlserver("ms25", "-i", "/dev/stdin", database="bloodql_test", input="set nocount on;\n" + sql, check=False)
        if done.returncode != 0:
            raise RuntimeError(f"{name}: {(done.stdout + done.stderr)[-600:]}")
        return done.stdout
    asks = {
        "postgres": [lab.PG, "psql", "-XqAt", "-v", "ON_ERROR_STOP=1", "-U", "postgres", "-d", "shop"],
        "mysql": [lab.MY, lab.MY_CLIENT, "-N", "-uroot", f"-p{lab.PASSWORD}", "--default-character-set=utf8mb4", "shop"],
        "clickhouse": ["ch26", "clickhouse", "client", "--password", lab.PASSWORD, "--multiquery"],
    }[name]
    sql = lab.words(sql) if name == "postgres" else lab.my_words(sql) if name == "mysql" else sql
    done = subprocess.run(["docker", "exec", "-i", lab.ours(asks[0]), *asks[1:]], input=sql, capture_output=True, text=True)
    errors = "\n".join(line for line in done.stderr.splitlines() if "Using a password" not in line)
    if done.returncode != 0:
        raise RuntimeError(f"{name}: {errors[-600:]}")
    return done.stdout


CREATE = {
    "postgres": "create table {t} (id bigint primary key, name text, price numeric(20,4), ok boolean, day date, at timestamptz, raw bytea, info jsonb, list text[])",
    "mysql": "create table {t} (id bigint primary key, name text, price decimal(20,4), ok tinyint(1), day date, at datetime(6), raw blob, info json) character set utf8mb4",
    "clickhouse": "create table {t} (id Int64, name Nullable(String), price Decimal(20,4), ok Bool, day Date32, at DateTime64(6, 'UTC'), list Array(String)) engine = MergeTree order by id",
    "sqlite": "create table {t} (id integer primary key, name text, price numeric, ok boolean, day date, at datetime, raw blob, share real)",
    "duckdb": "create table {t} (id bigint primary key, name varchar, price decimal(20,4), ok boolean, day date, \"at\" timestamptz, raw blob, info json, list varchar[])",
    "sqlserver": "create table {t} (id bigint primary key, name nvarchar(max), price decimal(20,4), ok bit, day date, at datetime2(6), raw varbinary(max))",
}


def fill(kind):
    rows = []
    for i, text in enumerate(TEXTS):
        number = LONG - i
        price = f"{'-' if i % 2 else ''}{1234567890123456 - i}.12{i}5" if kind != "sqlite" else f"{i}.25"
        ok, day, at = i % 2 == 0, f"20{10 + i}-02-28", f"20{10 + i}-02-28 23:59:59.12345{i}"
        if kind == "postgres":
            rows.append(f"({number}, {quoted(text)}, {price}, {str(ok).lower()}, '{day}', '{at}+00', '\\x00ff{i:02x}', {quoted(json.dumps({'a': [i, text]}))}, array['x', {quoted(text)}])")
        elif kind == "duckdb":
            rows.append(f"({number}, {quoted(text)}, {price}, {str(ok).lower()}, '{day}', '{at}+00', '\\x00\\xff\\x{i:02x}', {quoted(json.dumps({'a': [i, text]}))}, ['x', {quoted(text)}])")
        elif kind == "mysql":
            rows.append(f"({number}, {quoted(text, True)}, {price}, {int(ok)}, '{day}', '{at}', 0x00ff{i:02x}, {quoted(json.dumps({'a': [i, text]}), True)})")
        elif kind == "sqlserver":
            rows.append(f"({number}, {'null' if text is None else 'N' + quoted(text)}, {price}, {int(ok)}, '{day}', '{at}', 0x00ff{i:02x})")
        elif kind == "clickhouse":
            rows.append(f"({number}, {quoted(text, True)}, {price}, {str(ok).lower()}, '{day}', '{at}', ['x', {quoted(text or '', True)}])")
        else:
            rows.append(f"({number}, {quoted(text)}, {price}, {int(ok)}, '{day}', '{at}', x'00ff{i:02x}', 0.1 * {i + 2})")
    return f"insert into {TABLE} values " + ",\n".join(rows)


def cells(path):
    """The first sheet of an Excel file as rows of values, with what kind of cell each is."""
    with zipfile.ZipFile(path) as z:
        bad = z.testzip()
        sheet = z.read("xl/worksheets/sheet1.xml").decode()
        book = z.read("xl/workbook.xml").decode()
    assert bad is None
    import xml.etree.ElementTree as tree
    space = "{http://schemas.openxmlformats.org/spreadsheetml/2006/main}"
    out = []
    for row in tree.fromstring(sheet).iter(f"{space}row"):
        one = {}
        for i, c in enumerate(row.iter(f"{space}c")):
            # A cell without a place stands beside the one before it.
            text = "".join(t.text or "" for t in c.iter() if t.tag in (f"{space}t", f"{space}v"))
            if len(c):
                one[re.match(r"[A-Z]+", c.get("r")).group() if c.get("r") else "ABCDEFGHIJKLMNOP"[i]] = (c.get("t") or "n", text)
        out.append(one)
    return out, book


class Agent:
    """One running program that listens for tools, the way an agent starts it."""

    def __init__(self, env):
        self.run = subprocess.Popen([f"{ROOT}/build/bloodql", "mcp"], env=env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.n = 0
        self.ask("initialize", {"protocolVersion": "2025-06-18", "clientInfo": {"name": "files", "version": "1"}, "capabilities": {}})

    def ask(self, method, params):
        self.n += 1
        self.run.stdin.write(json.dumps({"jsonrpc": "2.0", "id": self.n, "method": method, "params": params}) + "\n")
        self.run.stdin.flush()
        return json.loads(self.run.stdout.readline())

    def tool(self, tool, **args):
        got = self.ask("tools/call", {"name": tool, "arguments": args})
        if "error" in got:
            return False, got["error"]["message"]
        return not got["result"].get("isError", False), got["result"]["content"][0]["text"]


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = dict(os.environ, BLOODQL_HOME=f"{home}/config", XDG_CONFIG_HOME=f"{home}/xdg", HOME=home, PATH=f"{home}/bin:{os.environ['PATH']}")
        os.makedirs(f"{home}/config")
        # A stand-in for the system's keyring, so the real one is never asked.
        os.mkdir(f"{home}/bin")
        with open(f"{home}/bin/secret-tool", "w") as f:
            f.write(f"#!/bin/sh\nprintf %s {lab.PASSWORD}\n")
        os.chmod(f"{home}/bin/secret-tool", 0o755)
        with open(f"{home}/config/connections.toml", "w") as f:
            for kind, port, user in (("postgres", lab.PG_PORT, "postgres"), ("mysql", lab.MY_PORT, "root"), ("clickhouse", 56426, "default")):
                f.write(f'[[connection]]\nid = "{kind}"\nname = "{kind}"\nengine = "{kind}"\nlabel = "local"\nchanges = "allow"\nagents = "read"\nhost = "127.0.0.1"\nport = "{port}"\ndatabase = "{"default" if kind == "clickhouse" else "shop"}"\nuser = "{user}"\nencryption = "off"\n')
            f.write(f'[[connection]]\nid = "sqlite"\nname = "sqlite"\nengine = "sqlite"\nlabel = "local"\nchanges = "allow"\nagents = "read"\nfile = "{home}/lab.db"\n')
            f.write(f'[[connection]]\nid = "duckdb"\nname = "duckdb"\nengine = "duckdb"\nlabel = "local"\nchanges = "allow"\nagents = "read"\nfile = "{home}/lab.duckdb"\n')
            f.write(f'[[connection]]\nid = "sqlserver"\nname = "sqlserver"\nengine = "sqlserver"\nlabel = "local"\nchanges = "allow"\nagents = "read"\n{SQLSERVER}')
        lite = sqlite3.connect(f"{home}/lab.db")

        def tell(kind, sql):
            if kind == "sqlite":
                lite.executescript(sql)
                lite.commit()
                return ""
            if kind == "duckdb":
                duck.ask(f"{home}/lab.duckdb", sql)
                return ""
            return server(kind, sql + ";")

        kinds = list(CREATE)
        agent = Agent(env)
        try:
            for kind in kinds:
                for t in (TABLE, TABLE + "_back"):
                    tell(kind, f"drop table if exists {t}")
                    tell(kind, CREATE[kind].format(t=t))
                tell(kind, fill(kind))
            wrong = {}
            files = {}
            for kind in kinds:
                for form in FORMS:
                    good, said = agent.tool("export_rows", connection=kind, sql=f"select * from {TABLE} order by id desc", format=form, name=f"{kind} rows", table=TABLE + "_back")
                    path = re.search(r" as (/.+?\.\w+)(?:\. |$)", said, re.S)
                    if not good or not path or not said.startswith(f"Saved {len(TEXTS)} rows"):
                        wrong[f"{kind} {form}"] = said
                    else:
                        files[kind, form] = path.group(1)
            check("EXPORT-01", "Every kind of database writes every form", not wrong, wrong)

            wrong = {}
            for kind in kinds:
                for form in ("csv", "tsv"):
                    if (kind, form) not in files:
                        continue
                    with open(files[kind, form], newline="", encoding="utf-8") as f:
                        text = f.read()
                    rows = list(csv.reader(text.splitlines(keepends=True), delimiter="\t" if form == "tsv" else ","))
                    ids = [row[0] for row in rows[1:]]
                    if rows[0][0] != "id" or ids != [str(LONG - i) for i in range(len(TEXTS))]:
                        wrong[f"{kind} {form} ids"] = ids
                    if [row[1] for row in rows[1:]] != [t or "" for t in TEXTS]:
                        wrong[f"{kind} {form} names"] = [row[1] for row in rows[1:]]
            # In a CSV of Postgres an empty text has quotes and a null has none, the way COPY writes and reads them.
            if ("postgres", "csv") in files:
                shown = open(files["postgres", "csv"], encoding="utf-8").read()
                if f'{LONG - 3},"",' not in shown or f"{LONG - 4},," not in shown:
                    wrong["empty and null"] = shown[-300:]
            check("EXPORT-02", "CSV and TSV read back as they were, with nulls apart from empty texts", not wrong, wrong)

            wrong = {}
            for kind in kinds:
                for form in ("json", "jsonl"):
                    if (kind, form) not in files:
                        continue
                    with open(files[kind, form], encoding="utf-8") as f:
                        rows = json.load(f) if form == "json" else [json.loads(line) for line in f]
                    if [r["id"] for r in rows] != [LONG - i for i in range(len(TEXTS))] or [r["name"] for r in rows] != TEXTS:
                        wrong[f"{kind} {form}"] = rows
                    if kind in ("postgres", "clickhouse", "duckdb") and [(r["ok"], r["list"]) for r in rows] != [(i % 2 == 0, ["x", t or "" if kind == "clickhouse" else t]) for i, t in enumerate(TEXTS)]:
                        wrong[f"{kind} {form} types"] = rows
                    if kind in ("postgres", "mysql", "duckdb") and rows[1]["info"] != {"a": [1, TEXTS[1]]}:
                        wrong[f"{kind} {form} info"] = rows[1]
            lists = {
                "postgres": ("select array[[1, null], [3, 4]] as a, '{}'::int[] as b, array[true, false, null] as c, array['{\"k\": [1, \"}\"]}']::jsonb[] as d, array[1.50, 2]::numeric[] as e, array['a \"b\" \\ c', '', 'null', '{,}'] as f, '[0:1]={7,8}'::int[] as g, array['2026-01-02'::date] as h",
                             {"a": [[1, None], [3, 4]], "b": [], "c": [True, False, None], "d": [{"k": [1, "}"]}], "e": [1.5, 2], "f": ['a "b" \\ c', "", "null", "{,}"], "g": "[0:1]={7,8}", "h": ["2026-01-02"]}),
                "clickhouse": ("select [[1, 2], []] as a, map('it''s', [1.5], 'b\\n', []) as b, (1, 'two', NULL) as c, tuple('one') as d, [toDate('2026-01-02')] as e, map(5, true) as f, CAST([], 'Array(String)') as g",
                               {"a": [[1, 2], []], "b": {"it's": [1.5], "b\n": []}, "c": [1, "two", None], "d": ["one"], "e": ["2026-01-02"], "f": {"5": True}, "g": []}),
                "duckdb": ("select [[1, null], [3, 4]] as a, []::int[] as b, map {'it''s': [1.5], 'b': []} as c, {'one': 1, 'the two': null, 'three': ['x']} as d, ['a \"b\" \\ c', '', 'null'] as e, [date '2026-01-02'] as f, '{\"k\": [1, \"}\"]}'::json as g",
                           {"a": [[1, None], [3, 4]], "b": [], "c": {"it's": [1.5], "b": []}, "d": {"one": 1, "the two": None, "three": ["x"]}, "e": ['a "b" \\ c', "", "null"], "f": ["2026-01-02"], "g": {"k": [1, "}"]}}),
            }
            for kind, (sql, want) in lists.items():
                good, said = agent.tool("export_rows", connection=kind, sql=sql, format="jsonl", name=f"{kind} lists")
                path = re.search(r" as (/.+?\.jsonl)", said)
                got = json.load(open(path.group(1), encoding="utf-8")) if good and path else said
                if got != want:
                    wrong[f"{kind} lists"] = got
            check("EXPORT-03", "JSON keeps numbers, yes and no, lists and documents as they are", not wrong, wrong)

            wrong = {}
            for kind in kinds:
                if (kind, "sql") not in files:
                    continue
                with open(files[kind, "sql"], encoding="utf-8") as f:
                    tell(kind, f.read().rstrip().rstrip(";"))
                t, b = TABLE, TABLE + "_back"
                if kind == "sqlite":
                    q = "select *, typeof(price), typeof(raw), typeof(share) from {} order by id"
                    same = lite.execute(q.format(t)).fetchall() == lite.execute(q.format(b)).fetchall()
                elif kind == "duckdb":
                    same = duck.ask(f"{home}/lab.duckdb", f"select count(*) from (select * from {t} except select * from {b})")[0][0] in (0, "0") and str(duck.ask(f"{home}/lab.duckdb", f"select count(*) from {b}")[0][0]) == str(len(TEXTS))
                elif kind == "clickhouse":
                    same = server(kind, f"select toString(tuple(*)) from {t} order by id") == server(kind, f"select toString(tuple(*)) from {b} order by id")
                elif kind in ("mysql", "sqlserver"):
                    same = server(kind, f"select count(*) from (select * from {t} except select * from {b}) x").strip() == "0" and server(kind, f"select count(*) from {b}").strip() == str(len(TEXTS))
                else:
                    same = server(kind, f"select count(*) from (select t::text from {t} t except select b::text from {b} b) x").strip() == "0" and server(kind, f"select count(*) from {b}").strip() == str(len(TEXTS))
                if not same:
                    wrong[kind] = "the copy differs"
            check("EXPORT-04", "SQL makes the same rows again in every kind of database", not wrong, wrong)

            wrong = {}
            for kind in kinds:
                if (kind, "xlsx") not in files:
                    continue
                rows, book = cells(files[kind, "xlsx"])
                # Excel keeps 15 digits of a number, so longer ones stay text.
                if rows[1]["A"][1] != str(LONG) or rows[1]["A"][0] == "n":
                    wrong[f"{kind} id"] = rows[1]["A"]
                if rows[2]["B"][1] != TEXTS[1] or rows[6]["B"] != (rows[2]["B"][0], "=1+1") or "B" in rows[5]:
                    wrong[f"{kind} names"] = (rows[2].get("B"), rows[6].get("B"), rows[5].get("B"))
                if rows[1]["E"] != ("n", "40237"):
                    wrong[f"{kind} day"] = rows[1]["E"]
            check("EXPORT-05", "Excel keeps dates as dates, long numbers whole, and a text that looks like a formula as text", not wrong, wrong)

            wrong = {}
            for kind in kinds:
                if (kind, "parquet") not in files:
                    continue
                box = lab.ours("ch26")
                with open(files[kind, "parquet"], "rb") as f:
                    done = subprocess.run(["docker", "exec", "-i", box, "clickhouse", "local", "--output_format_json_quote_64bit_integers", "0", "--input-format", "Parquet", "--table", "got", "-q", "select id, name, ok, toString(day) as day, toString(price) as price from got format JSONEachRow"], stdin=f, capture_output=True)
                done.stdout, done.stderr = done.stdout.decode(), done.stderr.decode()
                rows = [json.loads(line) for line in done.stdout.splitlines()]
                if [r["id"] for r in rows] != [LONG - i for i in range(len(TEXTS))] or [r["name"] for r in rows] != TEXTS or rows[0]["day"] != "2010-02-28":
                    wrong[kind] = done.stdout[:300] + done.stderr[:300]
                elif kind != "sqlite" and not rows[1]["price"].startswith("-1234567890123455.1215"):
                    wrong[f"{kind} price"] = rows[1]
            check("EXPORT-06", "Another program reads the Parquet files, with every type and value", not wrong, wrong)

            first = files.get(("sqlite", "csv"), "")
            before = open(first, "rb").read() if first else b""
            good, said = agent.tool("export_rows", connection="sqlite", sql="select 1 as one", format="csv", name="sqlite rows")
            check("EXPORT-07", "A file that is there is never written over", good and said.rstrip().endswith("sqlite rows 2.csv") and before != b"" and open(first, "rb").read() == before, said)

            folder = os.path.dirname(first)
            before = sorted(os.listdir(folder))
            wrong = {}
            for title, on, sql, form in (("a change", "postgres", f"delete from {TABLE}", "csv"), ("a mistake", "mysql", "select nope", "json"), ("a mistake after rows", "postgres", "select 1 / (5000 - i) from generate_series(1, 9000) i", "parquet"), ("another form", "sqlite", "select 1", "doc")):
                good, said = agent.tool("export_rows", connection=on, sql=sql, format=form, name="Broken")
                if good:
                    wrong[title] = said
            if sorted(os.listdir(folder)) != before or server("postgres", f"select count(*) from {TABLE};").strip() != str(len(TEXTS)):
                wrong["left behind"] = sorted(set(os.listdir(folder)) - set(before))
            check("EXPORT-08", "What fails leaves no file, and nothing is ever changed", not wrong, wrong)

            good, said = agent.tool("export_rows", connection="sqlite", sql="select 1 as one", format="csv", name="../../escaped")
            inside = [os.path.realpath(p) for p in re.findall(r" as (/.+?\.csv)", said)]
            check("EXPORT-09", "An agent can only write into the folder for exports", good and len(inside) == 1 and os.path.dirname(inside[0]) == os.path.realpath(folder), said)
        finally:
            agent.run.stdin.close()
            agent.run.wait(10)
            for kind in kinds:
                for t in (TABLE, TABLE + "_back"):
                    tell(kind, f"drop table if exists {t}")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()

"""Exports from every kind of database, imports the files again through the program itself, and compares the tables.

`--large N` does the same with N rows and watches the memory."""
import concurrent.futures
import fcntl
import gzip
import json
import os
import re
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time
import tomllib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import files
import lab

T = "arriving_lab"
KINDS = ("postgres", "mysql", "clickhouse", "sqlite", "sqlserver")
FORMS = ("csv", "tsv", "json", "jsonl", "xlsx", "parquet")


class Person(threading.Thread):
    """Holds the place of an open window, and allows what agents ask for."""

    def __init__(self, folder):
        super().__init__(daemon=True)
        self.folder, self.seen, self.says = folder, [], True
        os.makedirs(f"{folder}/requests", exist_ok=True)
        self.window = open(f"{folder}/window", "w")
        fcntl.flock(self.window, fcntl.LOCK_SH)
        self.start()

    def run(self):
        while True:
            time.sleep(0.02)
            try:
                names = os.listdir(f"{self.folder}/requests")
            except FileNotFoundError:
                # The test is over, and its folder is gone.
                return
            for name in names:
                if not name.endswith(".toml"):
                    continue
                path = f"{self.folder}/requests/{name[:-5]}"
                try:
                    with open(f"{path}.toml", "rb") as f:
                        r = tomllib.load(f)
                except (OSError, tomllib.TOMLDecodeError):
                    continue
                if os.path.exists(f"{path}.answer"):
                    continue
                self.seen.append(r)
                whole = "".join(f"{c['sql']}\n;;\n{c.get('rows', 'any')}\n" for c in r.get("change", [])) + "".join(r[part] for part in ("prepared", "wants", "settings", "guards", "does"))
                with open(f"{path}.new", "w", newline="") as f:
                    f.write("yes\n" + whole if self.says else "no")
                os.replace(f"{path}.new", f"{path}.answer")


def settle(home):
    """A home of its own with a connection to every kind of database, and the environment to use it in."""
    env = dict(os.environ, BLOODQL_HOME=f"{home}/config", XDG_CONFIG_HOME=f"{home}/xdg", HOME=home, PATH=f"{home}/bin:{os.environ['PATH']}")
    os.makedirs(f"{home}/config")
    os.mkdir(f"{home}/bin")
    with open(f"{home}/bin/secret-tool", "w") as f:
        f.write(f"#!/bin/sh\nprintf %s {lab.PASSWORD}\n")
    os.chmod(f"{home}/bin/secret-tool", 0o755)
    with open(f"{home}/config/connections.toml", "w") as f:
        for kind, port, user in (("postgres", 56419, "postgres"), ("mysql", 56490, "root"), ("clickhouse", 56426, "default")):
            f.write(f'[[connection]]\nid = "{kind}"\nname = "{kind}"\nengine = "{kind}"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\nhost = "127.0.0.1"\nport = "{port}"\ndatabase = "{"default" if kind == "clickhouse" else "shop"}"\nuser = "{user}"\nencryption = "off"\n')
        f.write(f'[[connection]]\nid = "sqlite"\nname = "sqlite"\nengine = "sqlite"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\nfile = "{home}/lab.db"\n')
        f.write(f'[[connection]]\nid = "sqlserver"\nname = "sqlserver"\nengine = "sqlserver"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\n{files.SQLSERVER}')
        f.write(f'[[connection]]\nid = "shut"\nname = "shut"\nengine = "sqlite"\nlabel = "local"\nchanges = "never"\nagents = "ask"\nfile = "{home}/lab.db"\n')
    return env


def main():
    large = int(sys.argv[sys.argv.index("--large") + 1]) if "--large" in sys.argv else 0
    only = [k for k in KINDS if k in sys.argv] or list(KINDS)
    check = files.check
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = settle(home)
        person = Person(f"{home}/config")

        def tell(kind, sql):
            if kind != "sqlite":
                return files.server(kind, sql + ";")
            lite = sqlite3.connect(f"{home}/lab.db", timeout=20)
            lite.executescript(sql)
            lite.commit()
            lite.close()

        def clean(kind):
            for form in ("", "_csv", "_tsv", "_json", "_jsonl", "_xlsx", "_parquet", "_new", "_bad", "_all"):
                tell(kind, f"drop table if exists {T}{form}")

        def export(agent, kind, table, form, name):
            good, said = agent.tool("export_rows", connection=kind, sql=f"select * from {table} order by id", format=form, name=name)
            path = re.search(r" as (/.+?\.\w+)(?:\. |$)", said, re.S)
            return path.group(1) if good and path else said

        def text_of(path):
            return open(path, "rb").read() if path.startswith("/") else path.encode()

        agents = {kind: files.Agent(env) for kind in only}
        try:
            if large:
                return big(agents, only, large, tell, export, clean)

            def round_trip(kind):
                """Every form out and in again, into a table made the same way."""
                wrong, agent = {}, agents[kind]
                clean(kind)
                tell(kind, files.CREATE[kind].format(t=T))
                tell(kind, files.fill(kind).replace(files.TABLE, T))
                before = text_of(export(agent, kind, T, "jsonl", f"{kind} before"))
                for form in FORMS:
                    path = export(agent, kind, T, form, f"{kind} {form}")
                    tell(kind, files.CREATE[kind].format(t=f"{T}_{form}"))
                    good, said = agent.tool("import_file", connection=kind, file=path, table=f"{T}_{form}", reason="A test")
                    after = text_of(export(agent, kind, f"{T}_{form}", "jsonl", f"{kind} after {form}"))
                    if form == "xlsx":
                        # Excel keeps 15 digits of a number and writes 0.7 as 0.70000000000000007, so that is what it means.
                        after, was = (re.sub(rb'("share": )([\d.]+)', lambda m: m[1] + b"%.15g" % float(m[2]), t) for t in (after, before))
                    else:
                        was = before
                    if not good or after != was:
                        wrong[f"{kind} {form}"] = (said, [(a, b) for a, b in zip(before.split(b"\n"), after.split(b"\n")) if a != b][:1])
                return wrong

            with concurrent.futures.ThreadPoolExecutor(4) as pool:
                wrong = {k: v for one in pool.map(round_trip, only) for k, v in one.items()}
            if "clickhouse" in only:
                a, b, agent = T, f"{T}_new", agents["clickhouse"]
                clean("clickhouse")
                tell("clickhouse", f"create table {a} (id Int64, a Array(Array(Int8)), b Map(String, Array(Float64)), c Tuple(Int8, String, Nullable(String)), d Tuple(String), e Array(Tuple(name String, day Date)), f Map(UInt8, Bool), g Array(Nullable(String)), h Array(LowCardinality(String)), i Tuple(x Decimal(10,2), y Array(String))) engine=MergeTree order by id; insert into {a} values (1, [[1,2],[]], map('it''s \\n',[1.5],'b',[]), (1,'t''w\\\\o',NULL), tuple('one, \"(x)'), [('a b, (c)','2026-01-02'),('','2026-02-03')], map(5,true), [NULL,'NULL','n'], ['é','\\t'], (1.50, ['[',']'])), (2, [], map(), (0,'','x'), tuple(''), [], map(), [], [], (0, [])); create table {b} as {a}")
                want = files.server("clickhouse", f"select * from {a} order by id format JSONEachRow;")
                for form in FORMS:
                    path = export(agent, "clickhouse", a, form, "nested")
                    good, said = agent.tool("import_file", connection="clickhouse", file=path, table=b, reason="A test")
                    got = files.server("clickhouse", f"select * from {b} order by id format JSONEachRow; truncate table {b};")
                    if got != want or not want.strip():
                        wrong[f"nested {form}"] = (said, got)
                clean("clickhouse")
            check("IMPORT-04", "What was exported comes back the same in every form and every database", not wrong, wrong)

            rows, bad = [], []
            for i in range(1, 20001):
                n, day = str(i * 7 % 1000), f"2026-{i % 12 + 1:02}-{i % 28 + 1:02}"
                if i % 100 == 50:
                    bad.append(i + 1)
                    n, day = ("many", day) if i % 200 == 50 else (n, "2026-02-30")
                rows.append(f"{i},{n},{day},note {i}")
            with open(f"{home}/bad.csv", "w") as f:
                f.write("id,n,day,note\n" + "\n".join(rows) + "\n")

            def misfits(kind):
                wrong, agent = {}, agents[kind]
                good, said = agent.tool("import_file", connection=kind, file=f"{home}/bad.csv", table=f"{T}_bad", reason="A test")
                if good or "200 rows do not fit, so nothing was imported." not in said or f"Line {bad[0]}, n, many. This is not a number." not in said:
                    wrong[f"{kind} stops"] = said
                good, said = agent.tool("list_tables", connection=kind)
                if f"{T}_bad" in said:
                    wrong[f"{kind} leaves a table"] = said
                good, said = agent.tool("import_file", connection=kind, file=f"{home}/bad.csv", table=f"{T}_bad", skip_bad_rows="yes", reason="A test")
                if not good or "19,800 rows went into" not in said or "200 did not fit" not in said or f"Line {bad[1]}, day, 2026-02-30." not in said:
                    wrong[f"{kind} leaves out"] = said
                good, said = agent.tool("run_query", connection=kind, sql=f"select count(*) as many, sum(n) as total, count(distinct id) as ids from {T}_bad")
                total = sum(int(r.split(",")[1]) for r in rows if r.split(",")[1] != "many" and not r.split(",")[2].endswith("02-30"))
                if f"19800" not in said or str(total) not in said:
                    wrong[f"{kind} counts"] = said
                # The same rows once more are all there already, wherever a key can say so.
                if kind != "clickhouse":
                    good, said = agent.tool("import_file", connection=kind, file=f"{home}/bad.csv", table=f"{T}_bad", reason="A test")
                    count = agent.tool("run_query", connection=kind, sql=f"select count(*) as many from {T}_bad")[1]
                    if good or "do not fit" not in said or "19800" not in count:
                        wrong[f"{kind} twice"] = (said, count)
                return wrong

            with concurrent.futures.ThreadPoolExecutor(4) as pool:
                wrong = {k: v for one in pool.map(misfits, only) for k, v in one.items()}
            check("IMPORT-05", "Rows that do not fit are named with their line, and stay out only when somebody says so", not wrong, wrong)

            if "postgres" in only:
                with open(f"{home}/money.csv", "w") as f:
                    f.write('id,price\n1,1234.50\n2,"$1,234.56"\n3,-3.45\n4,"$1,000,000.10"\n')
                clean("postgres")
                tell("postgres", f"create table {T}_new (id int primary key, price money)")
                good, said = agents["postgres"].tool("import_file", connection="postgres", file=f"{home}/money.csv", table=f"{T}_new", reason="A test")
                got = agents["postgres"].tool("run_query", connection="postgres", sql=f"select price::numeric::text as price from {T}_new order by id")[1]
                check("IMPORT-17", "Money goes into Postgres with and without its sign", good and json.loads(got).get("rows") == [["1234.50"], ["1234.56"], ["-3.45"], ["1000000.10"]], (said, got))
                clean("postgres")

            wrong = {}
            script = f"-- a; comment\ncreate table {T}_new (id int, note {{text}});\ninsert into {T}_new values (1, 'a;b'), (2, 'it''s');\ninsert into {T}_new values (3, 'last')"
            for kind in only:
                path = f"{home}/{kind}.sql.gz"
                with gzip.open(path, "wt") as f:
                    f.write(script.format(text="varchar(50)") if kind != "clickhouse" else script.format(text="String").replace(";\ninsert", " engine = MergeTree order by id;\ninsert", 1))
                good, said = agents[kind].tool("import_file", connection=kind, file=path, reason="A test")
                count = agents[kind].tool("run_query", connection=kind, sql=f"select note from {T}_new order by id")[1]
                # Without a GO in it, SQL Server gets the whole file at once.
                if not good or ("1 batch ran" if kind == "sqlserver" else "3 statements ran") not in said or '"a;b"' not in count or "last" not in count:
                    wrong[kind] = (said, count)
                asked = person.seen[-1]
                if "run " not in asked["wants"] or f"create table {T}_new" not in asked["settings"]:
                    wrong[f"{kind} asks"] = asked
                with open(f"{home}/broken.sql", "w") as f:
                    f.write(f"insert into {T}_new values (4, 'x');\nselect nothing from nowhere;\n")
                good, said = agents[kind].tool("import_file", connection=kind, file=f"{home}/broken.sql", reason="A test")
                count = agents[kind].tool("run_query", connection=kind, sql=f"select count(*) as c from {T}_new")[1]
                want = "3" if kind in ("postgres", "sqlite", "sqlserver") else "4"
                if good or "Line 2" not in said or f'"rows":[[{want}]]' not in count.replace('"' + want + '"', want):
                    wrong[f"{kind} broken"] = (said, count)
            check("IMPORT-06", "An SQL file runs whole, and where the database can, a mistake takes all of it back", not wrong, wrong)

            wrong = {}
            kind = only[0]
            n = len(person.seen)
            for title, args, want in (("never", {"connection": "shut"}, "set to never change"), ("no file", {"file": "/nowhere.csv"}, "There is no file"), ("another kind", {"file": "/etc/hostname"}, "BloodQL imports"), ("no column", {"columns": "nothing = x"}, "no column called nothing")):
                good, said = agents[kind].tool("import_file", **{"connection": kind, "file": f"{home}/bad.csv", "table": f"{T}_no", "reason": "A test", **args})
                if good or want not in said:
                    wrong[title] = said
            for kind in only:
                clean(kind)
                tell(kind, f"create table {T}_new " + {
                    "postgres": "(id bigint generated always as identity primary key, note text default 'x', twice bigint generated always as (n * 2) stored, n bigint not null, city text not null)",
                    "mysql": "(id bigint auto_increment primary key, note text, twice bigint generated always as (n * 2), n bigint not null, city varchar(20) not null)",
                    "clickhouse": "(id UInt64 default 7, note String, twice Int64 materialized n * 2, n Int64, city String) engine = MergeTree order by n",
                    "sqlite": "(id integer primary key, note text default 'x', twice integer generated always as (n * 2), n bigint not null, city text not null)",
                    "sqlserver": "(id bigint identity primary key, note nvarchar(50) default 'x', twice as (n * 2), n bigint not null, city nvarchar(20) not null)"}[kind])
                with open(f"{home}/some.csv", "w") as f:
                    f.write("n,twice\n1,9\n2,9\n")
                agent = agents[kind]
                if kind != "clickhouse":
                    good, said = agent.tool("import_file", connection=kind, file=f"{home}/some.csv", table=f"{T}_new", reason="A test")
                    if good or "needs a value in city" not in said:
                        wrong[f"{kind} lacks"] = said
                with open(f"{home}/some.csv", "w") as f:
                    f.write("n,twice,Town\n1,9,Bor\n2,9,Ruma\n")
                good, said = agent.tool("import_file", connection=kind, file=f"{home}/some.csv", table=f"{T}_new", columns="n = n\nTown = city", reason="A test")
                got = agent.tool("run_query", connection=kind, sql=f"select n, twice, city from {T}_new order by n")[1].replace('"', "")
                if not good or "[[1,2,Bor],[2,4,Ruma]]" not in got:
                    wrong[f"{kind} worked out"] = (said, got)
                clean(kind)
            n += len(only)
            if len(person.seen) != n:
                wrong["asked"] = person.seen[n:]
            person.says = False
            good, said = agents[kind].tool("import_file", connection=kind, file=f"{home}/bad.csv", table=f"{T}_no", reason="A test")
            if good or "said no" not in said or f"{T}_no" in agents[kind].tool("list_tables", connection=kind)[1]:
                wrong["no"] = said
            person.says = True
            # Everything that is odd comes after the rows that are looked at.
            with open(f"{home}/late.csv", "w") as f:
                f.write("id,n,note\n" + "".join(f"{i},{i % 9},short\n" for i in range(1, 120001)) + f"120001,,\n120002,7,{'long ' * 20000}\n")
            for kind in only:
                agent = agents[kind]
                clean(kind)
                looked = agent.tool("look_at_file", connection=kind, file=f"{home}/late.csv")[1]
                good, said = agent.tool("import_file", connection=kind, file=f"{home}/late.csv", table=f"{T}_new", reason="A test")
                got = agent.tool("run_query", connection=kind, sql=f"select count(*) as a, count(n) as b, max({"len" if kind == "sqlserver" else "length"}(note)) as c from {T}_new")[1]
                if "more than 100,000 rows" not in looked or not good or not re.search(r'120002"?,"?120001"?,"?(100000|99999)', got):
                    wrong[f"{kind} late"] = (looked[:80], said, got)
                clean(kind)
            check("IMPORT-07", "Nothing comes in without a person or where nothing may change, and what comes late in a file still fits", not wrong, wrong)
            # Enough rows to see memory grow, if it did. The full size is for `--large`.
            big(agents, only, 250000, tell, export, clean, ("csv", "parquet"))
        finally:
            for one in agents.values():
                one.run.stdin.close()
                one.run.wait(20)
            for kind in only:
                clean(kind)
    return 1 if files.failed else 0


def many(n):
    """How each database makes n rows of a table by itself."""
    return {
        "postgres": f"create table {T}_all as select i::bigint as id, 'name ' || i as name, ((i * 7 % 100000)::numeric / 100)::numeric(12, 2) as price, i % 3 = 0 as ok, date '2020-01-01' + (i % 2000)::int as day from generate_series(1, {n}) i",
        "mysql": f"set session cte_max_recursion_depth = {n + 1}; create table {T}_all (id bigint primary key, name text, price decimal(18, 2), ok boolean, day date) as with recursive g(i) as (select 1 union all select i + 1 from g where i < {n}) select i as id, concat('name ', i) as name, (i * 7 % 100000) / 100 as price, i % 3 = 0 as ok, date_add('2020-01-01', interval i % 2000 day) as day from g",
        "clickhouse": f"create table {T}_all engine = MergeTree order by id as select toInt64(number + 1) as id, concat('name ', toString(id)) as name, toDecimal64(id * 7 % 100000, 2) / 100 as price, (id % 3 = 0)::Bool as ok, toDate32('2020-01-01') + id % 2000 as day from numbers({n})",
        "sqlite": f"create table {T}_all as with recursive g(i) as (select 1 union all select i + 1 from g where i < {n}) select i as id, 'name ' || i as name, (i * 7 % 100000) / 100.0 as price, i % 3 = 0 as ok, date('2020-01-01', (i % 2000) || ' days') as day from g",
        "sqlserver": f"with ten as (select v from (values (0), (0), (0), (0), (0), (0), (0), (0), (0), (0)) t(v)), g as (select top ({n}) convert(bigint, row_number() over (order by (select null))) as i from ten a, ten b, ten c, ten d, ten e, ten f, ten h) select isnull(i, 0) as id, concat(N'name ', i) as name, convert(decimal(18, 2), (i * 7 % 100000) / 100.0) as price, convert(bit, iif(i % 3 = 0, 1, 0)) as ok, dateadd(day, i % 2000, convert(date, '2020-01-01')) as day into {T}_all from g",
    }


def big(agents, kinds, n, tell, export, clean, forms=FORMS):
    """ALL-14, with as many rows as somebody has patience for."""

    def plain(said):
        """The rows without the time it took, and 5.00 the same as 5."""
        return [re.sub(r"\.0+$", "", v) for v in json.loads(said)["rows"][0]] if said.startswith("{") else said

    sums = "select count(*) as a, sum(id) as b, sum(price) as c, sum(case when ok then id else 0 end) as d, min(day) as e, max(day) as f, count(distinct name) as g from "
    for kind in kinds:
        agent = agents[kind]
        clean(kind)
        tell(kind, many(n)[kind])
        # A sum of real numbers in SQLite differs in its last digits with the order, so cents are counted there.
        ask = sums.replace("sum(price)", "sum(cast(round(price * 100) as integer))") if kind == "sqlite" else sums.replace("when ok then", "when ok = 1 then") if kind == "sqlserver" else sums
        want = agent.tool("run_query", connection=kind, sql=ask + f"{T}_all")[1]
        for form in forms:
            if form == "xlsx" and n > 1048575:
                continue
            began = time.time()
            path = export(agent, kind, f"{T}_all", form, "all")
            out = time.time() - began
            began = time.time()
            good, said = agent.tool("import_file", connection=kind, file=path, table=f"{T}_{form}", reason="A test")
            back = time.time() - began
            got = agent.tool("run_query", connection=kind, sql=ask + f"{T}_{form}")[1]
            with open(f"/proc/{agent.run.pid}/status") as f:
                memory = int(re.search(r"VmHWM:\s+(\d+)", f.read()).group(1)) // 1024
            files.check("IMPORT-08", f"{kind} {form}, {n:,} rows, out {out:.1f} s, in {back:.1f} s, {os.path.getsize(path) >> 20 if path.startswith('/') else 0} MB, at most {memory} MB of memory", good and plain(got) == plain(want) and memory < 200, (said, got, want))
            if path.startswith("/"):
                os.remove(path)
            tell(kind, f"drop table if exists {T}_{form}")
        clean(kind)
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())

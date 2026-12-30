"""Copies tables between every two kinds of database through the program itself, and compares what came out.

`--large N` does it with N rows and watches the memory, and `--far` only looks at odd days and numbers."""
import json
import os
import re
import sqlite3
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import arriving
import files

T = "crossing_lab"
KINDS = arriving.KINDS
PAIRS = [(a, b) for a in KINDS for b in KINDS]


def main():
    large = int(sys.argv[sys.argv.index("--large") + 1]) if "--large" in sys.argv else 0
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = arriving.settle(home)
        person = arriving.Person(f"{home}/config")
        sqlite3.connect(f"{home}/lab.db").execute("create table first (a)").connection.close()
        agent = files.Agent(env)

        def tell(kind, sql):
            if kind != "sqlite":
                return files.server(kind, sql + ";")
            lite = sqlite3.connect(f"{home}/lab.db", timeout=20)
            lite.executescript(sql)
            lite.commit()
            lite.close()

        def clean(kind):
            for name in ("", "_there", "_back", "_all", "_few", "_other"):
                tell(kind, f"drop table if exists {T}{name}")

        def copy(a, table, b, into, **more):
            return agent.tool("copy_table", connection=a, table=table, to=b, into=into, reason="A test", **more)

        def ask(kind, sql):
            return agent.tool("run_query", connection=kind, sql=sql)[1]

        try:
            if "--far" in sys.argv:
                far_days(tell, clean, copy, ask)
                bare_json(tell, clean, copy, ask)
                return 1 if files.failed else 0
            if not large:
                there_and_back(tell, clean, copy, ask)
                refusals(person, agent, tell, clean, copy, ask)
                far_days(tell, clean, copy, ask)
                bare_json(tell, clean, copy, ask)
            big(agent, large or 250000, tell, clean, copy, ask)
        finally:
            agent.run.stdin.close()
            agent.run.wait(20)
            for kind in KINDS:
                clean(kind)
    return 1 if files.failed else 0


def there_and_back(tell, clean, copy, ask):
    """What went into another database and came back has to be what it was."""
    wrong = {}
    for a, b in PAIRS:
        clean(a)
        clean(b)
        tell(a, files.CREATE[a].format(t=T))
        tell(a, files.fill(a).replace(files.TABLE, T))
        tell(a, files.CREATE[a].format(t=f"{T}_back"))
        first, one = copy(a, T, b, f"{T}_there")
        second, two = copy(b, f"{T}_there", a, f"{T}_back")
        # SQLite keeps a time as text, and the zeros at its end mean nothing. MariaDB keeps JSON the way it was written.
        def plain(v):
            if isinstance(v, str) and v.startswith('{"a"'):
                return json.dumps(json.loads(v))
            return re.sub(r"(:\d\d\.\d*?)0+$", r"\1", v) if isinstance(v, str) else v

        was, now = ([[plain(v) for v in r] for r in json.loads(ask(a, f"select * from {t} order by id"))["rows"]] for t in (T, f"{T}_back"))
        if not first or not second or was != now or not was:
            wrong[f"{a} and {b}"] = (one, two, [(x, y) for r, q in zip(was, now) for x, y in zip(r, q) if x != y][:4])
        clean(a)
        clean(b)
    files.check("CROSS-03", "A table that went into another database and came back is what it was", not wrong, wrong)


def refusals(person, agent, tell, clean, copy, ask):
    wrong = {}
    for kind in KINDS:
        clean(kind)
        end = " engine = MergeTree order by id" if kind == "clickhouse" else ""
        text = "String" if kind == "clickhouse" else "varchar(20)"
        tell(kind, f"create table {T} (id int not null, word {text} not null, extra {text} not null){end}; insert into {T} values (1, '10', 'a'), (2, 'many', 'b'), (3, '30', 'c')")
        # Another table with other names, and a type that one of the words does not fit.
        tell(kind, f"create table {T}_few (id int not null, amount int not null){end}")
    seen = len(person.seen)
    for title, args, want in (("the same table", {"to": "postgres"}, "the same table"), ("never", {"to": "shut"}, "set to never change"), ("nothing there", {"table": "nowhere"}, "has no table called nowhere"), ("no column", {"columns": "nothing = x"}, "no column called nothing"), ("nowhere", {"to": "moon"}, "")):
        good, said = agent.tool("copy_table", **{"connection": "postgres", "table": T, "to": "mysql", "reason": "A test", **args})
        if good or want not in said:
            wrong[title] = said
    if len(person.seen) != seen:
        wrong["asked for nothing"] = person.seen[seen:]
    person.says = False
    good, said = copy("postgres", T, "mysql", f"{T}_other")
    if good or "said no" not in said or f"{T}_other" in agent.tool("list_tables", connection="mysql")[1]:
        wrong["no"] = said
    person.says = True
    files.check("CROSS-04", "Nothing is copied without a person, onto itself or where nothing may change", not wrong, wrong)

    wrong = {}
    for a, b in PAIRS:
        tell(b, f"truncate table {T}_few" if b != "sqlite" else f"delete from {T}_few")
        good, said = copy(a, T, b, f"{T}_few", columns="id = id\nword = amount")
        count = json.loads(ask(b, f"select count(*) from {T}_few"))["rows"][0][0]
        if good or not re.search(r"\n(Row|id) 2, (amount|word), many", said) or str(count) != "0":
            wrong[f"{a} to {b} stops"] = (said, count)
        good, said = copy(a, T, b, f"{T}_few", columns="id = id\nword = amount", skip_bad_rows="yes")
        rows = json.loads(ask(b, f"select id, amount from {T}_few order by id"))["rows"]
        if not good or "1 did not fit" not in said or [[int(v) for v in r] for r in rows] != [[1, 10], [3, 30]]:
            wrong[f"{a} to {b} leaves out"] = (said, rows)
    for kind in KINDS:
        clean(kind)
    files.check("CROSS-05", "Chosen columns go into a table that is there, and a row that does not fit stops all or stays out", not wrong, wrong)


def far_days(tell, clean, copy, ask):
    """Postgres has days without an end, before the year one and after 9999, and numbers that are none."""
    rows = [
        (71, "0044-03-15 12:30:00+00 BC", "0044-03-15 BC", "1.50"),
        (72, "12024-05-01 10:00:00+00", "12024-05-01", "2.50"),
        (73, "infinity", "-infinity", "3.50"),
        (74, "2024-05-01 10:00:00+00", "2024-05-01", "NaN"),
        (75, "2024-05-01 10:00:00+00", "2024-05-01", "5.50"),
    ]
    clean("postgres")
    made = "id int primary key, moment timestamptz, day date, amount numeric(10, 2)"
    tell("postgres", f"create table {T} ({made}); insert into {T} values " + ", ".join(f"({i}, '{m}', '{d}', '{n}')" for i, m, d, n in reversed(rows)))
    wrong = {}
    for b in KINDS:
        if b != "postgres":
            clean(b)
        good, said = copy("postgres", T, b, f"{T}_there")
        if b == "postgres":
            same = json.loads(ask(b, f"select (select count(*) from {T}), count(*) from {T} a join {T}_there b on a::text = b::text"))["rows"][0]
            if not good or [str(v) for v in same] != ["5", "5"]:
                wrong[b] = (said, same)
        elif b == "sqlite":
            # Days are text there. Only the number that is none has no place.
            if good or "id 74, amount, NaN. This database cannot keep a number like this." not in said or said.count("\nid ") != 1:
                wrong[b] = said
            good, said = copy("postgres", T, b, f"{T}_there", skip_bad_rows="yes")
            kept = json.loads(ask(b, f"select id, moment, day from {T}_there order by id"))["rows"] if good else said
            if not good or len(kept) != 4 or [[r[1], r[2]] for r in kept[:3]] != [[m, d] for _, m, d, _ in rows[:3]]:
                wrong[f"{b} without them"] = (said, kept)
        else:
            # Each row is told by its key, and says what the database cannot keep.
            told = [f"id {i}, {c}, {v}. This database cannot keep a {w} like this." for i, c, v, w in ((71, "day", rows[0][2], "date"), (72, "moment", rows[1][1], "date"), (73, "moment", "infinity", "date"), (74, "amount", "NaN", "number"))]
            if good or any(one not in said for one in told) or "id 75" in said:
                wrong[b] = said
            good, said = copy("postgres", T, b, f"{T}_there", skip_bad_rows="yes")
            kept = json.loads(ask(b, f"select id from {T}_there"))["rows"] if good else said
            if not good or [[int(v) for v in r] for r in kept] != [[75]]:
                wrong[f"{b} without them"] = (said, kept)
    for kind in KINDS:
        clean(kind)
    files.check("CROSS-10", "Days without an end stay what they are where they can, and rows that do not fit are told by their key", not wrong, wrong)


def bare_json(tell, clean, copy, ask):
    """JSON does not have to be an object. Alone, a text and a number look alike without their quotes."""
    values = ['"just text"', '"12"', '""', '"null"', '"a \\"b\\" \\\\ c"', '" x "', "12", "true", "[1]", '{"a": "b"}', '"[1]"', "null", '{"a": null}', None]
    wrong = {}
    for b in KINDS:
        clean("postgres")
        clean(b)
        tell("postgres", f"create table {T} (id int primary key, word jsonb); create table {T}_back (id int primary key, word jsonb); insert into {T} values " + ", ".join(f"({i}, '{v}')" if v else f"({i}, null)" for i, v in enumerate(values)))
        first, one = copy("postgres", T, b, f"{T}_there")
        second, two = copy(b, f"{T}_there", "postgres", f"{T}_back")
        bad = json.loads(ask("postgres", f"select a.word::text, b.word::text from {T} a left join {T}_back b using (id) where a.word is distinct from b.word"))["rows"]
        if not first or not second or bad:
            wrong[b] = (one, two, bad)
    for kind in KINDS:
        clean(kind)
    files.check("CROSS-11", "JSON that is only a text or a number comes back as the same JSON", not wrong, wrong)


def big(agent, n, tell, clean, copy, ask):
    sums = "select count(*), sum(id), {cents}, sum(case when ok then id else 0 end), count(distinct name), min(day), max(day) from "

    def total(kind, table):
        cents = "sum(cast(round(price * 100) as integer))" if kind in ("sqlite", "postgres") else "sum(toInt64(round(price * 100)))" if kind == "clickhouse" else "sum(cast(round(price * 100) as signed))"
        sql = sums.format(cents=cents) + table
        if kind == "sqlserver":
            sql = f"select count(*), sum(convert(bigint, id)), sum(convert(bigint, round(price * 100, 0))), sum(case when ok = 1 then convert(bigint, id) else 0 end), count(distinct name collate Latin1_General_100_BIN2), convert(char(10), min(day), 23), convert(char(10), max(day), 23) from {table}"
        row = json.loads(ask(kind, sql))["rows"][0]
        return [str(v) for v in row]

    for kind in KINDS:
        clean(kind)
        make = arriving.many(n)[kind].replace(arriving.T, T)
        # A table that SQLite makes from a question has no types to go by.
        tell(kind, make if kind != "sqlite" else make.replace(" as with", " (id integer primary key, name text, price numeric(12, 2), ok boolean, day date); insert into crossing_lab_all with"))
    for a, b in PAIRS:
        want = total(a, f"{T}_all")
        began = time.time()
        good, said = copy(a, f"{T}_all", b, f"{T}_there")
        took = time.time() - began
        got = total(b, f"{T}_there") if good else said
        with open(f"/proc/{agent.run.pid}/status") as f:
            memory = int(re.search(r"VmHWM:\s+(\d+)", f.read()).group(1)) // 1024
        files.check("CROSS-06", f"{a} to {b}, {n:,} rows in {took:.1f} s, at most {memory} MB of memory", good and got == want and memory < 250, (said, got, want))
        tell(b, f"drop table if exists {T}_there")


if __name__ == "__main__":
    sys.exit(main())

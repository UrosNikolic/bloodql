"""Imports files into tables of SQL Server that are ordered in several ways, with rows in order, out of it and twice, and
compares every row. tools/in_order.py NAME, where NAME is one of the lab's servers."""
import csv
import hashlib
import os
import random
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import arriving
import files
import lab

# More than two batches of 100,000 rows.
MANY = 230000
TABLES = {
    "one key": "id int not null primary key, a int, t nvarchar(50)",
    "a key going down": "id int not null, a int, t nvarchar(50), primary key clustered (id desc)",
    "two keys": "id int not null, a int not null, t nvarchar(50), primary key clustered (a, id desc)",
    "other sizes": "id bigint not null primary key, a smallint, t varchar(50)",
    "no order": "id int not null primary key nonclustered, a int, t nvarchar(50)",
    "an order that repeats": "id int not null, a int not null, t nvarchar(50), index ix clustered (a)",
}


def orders():
    up = list(range(-1000, MANY - 1000))

    def but(**places):
        rows = up[:]
        for place, value in places.items():
            rows[int(place[1:])] = value
        return rows

    mixed = up[:]
    random.Random(5).shuffle(mixed)
    return {
        "in order": up, "backwards": up[::-1], "mixed": mixed,
        "two swapped": but(_150000=up[150001], _150001=up[150000]),
        "two swapped where a batch ends": but(_99999=up[100000], _100000=up[99999]),
        "the end of a batch is the smallest": but(_99999=-7000), "the last is the smallest": but(_229999=-5000),
        "one twice": but(_170000=up[169000]), "one twice in a row": but(_170000=up[169999]),
    }


# What a file says, and what the table keeps of it. Nothing means that the row is refused by the app, before the server sees it.
VALUES = {
    "decimal(38,0)": {"1e20": "100000000000000000000", "1.5E+3": "1500", "-2.50e1": "-25", "123456789012345678901234567890": "123456789012345678901234567890", "1e40": None, "1" * 39: None, "0e99": "0"},
    "decimal(10,3)": {"1e-3": "0.001", "12e2": "1200.000", "1e15": None, "1234567.891": "1234567.891", "00012.5": "12.500"},
    "varbinary(8000)": {"0x" + "ab" * 8000: "8000", "0x" + "ab" * 8001: None},
    "nchar(5)": {"abcde": "abcde", "abcdef": None},
    "nvarchar(4000)": {"ž" * 4000: "ž" * 4000, "x" * 4001: None, "\U0001f600" * 2000: "\U0001f600" * 2000, "\U0001f600" * 2001: None},
    "sql_variant": {"x" * 4000: "x" * 4000, "x" * 9000: None},
    "uniqueidentifier": {"{6F9619FF-8B86-D011-B42D-00C04FC964FF}": "6F9619FF-8B86-D011-B42D-00C04FC964FF", "x" * 9000: None},
}


def limits(name, agent, home, ask, table):
    """Values at the edge of what a column keeps are stored as they are or refused, and never changed."""
    wrong = {}
    for kind, values in VALUES.items():
        ask(f"drop table if exists {table}; create table {table} (id int primary key, v {kind})")
        good = [v for v, kept in values.items() if kept is not None]
        with open(f"{home}/good.csv", "w", newline="", encoding="utf-8") as f:
            csv.writer(f).writerows([("id", "v"), *enumerate(good)])
        fine, said = agent.tool("import_file", connection="it", file=f"{home}/good.csv", table=table, reason="Trying limits")
        shown = "convert(nvarchar(10), datalength(v))" if kind.startswith("varbinary") else "convert(nvarchar(max), v)"
        for i, v in enumerate(good):
            mark = hashlib.sha256(values[v].encode("utf-16-le")).hexdigest()
            same = ask(f"select iif(convert(varchar(64), hashbytes('SHA2_256', {shown}), 2) = '{mark}', 'same', left({shown}, 60)) from {table} where id = {i}")
            if not fine or same != "same":
                wrong[f"{kind} {v[:40]}"] = (same, said[:200])
        for v in [v for v, kept in values.items() if kept is None]:
            with open(f"{home}/bad.csv", "w", newline="", encoding="utf-8") as f:
                csv.writer(f).writerows([("id", "v"), (900, v)])
            fine, said = agent.tool("import_file", connection="it", file=f"{home}/bad.csv", table=table, reason="Trying limits")
            if fine or ask(f"select count(*) from {table} where id = 900") != "0" or "connection" in said.lower():
                wrong[f"{kind} {v[:40]}"] = ("was not refused", said[:300])
    return wrong


def fresh(name, agent, home, ask, table):
    """A new table made from a file gets text columns that are quick to load and can have an index, and every value whole."""
    wrong = {}

    def bring(rows, **more):
        ask(f"drop table if exists {table}")
        with open(f"{home}/fresh.csv", "w", newline="", encoding="utf-8") as f:
            out = csv.writer(f)
            out.writerow(("id", "t"))
            out.writerows(rows)
        good, said = agent.tool("import_file", connection="it", file=f"{home}/fresh.csv", table=table, reason="Trying a new table", **more)
        return good, said, ask(f"select concat(type_name(user_type_id), ' ', max_length) from sys.columns where object_id = object_id('{table}') and name = 't'")

    # The first hundred thousand rows are looked at, the others are not.
    many = [(i, f"ž {i}") for i in range(100500)]
    for title, rows, kind in (("short", [(1, "a"), (2, "ž" * 100)], "nvarchar 510"), ("longer", [(1, "ž" * 4000)], "nvarchar -1"), ("middle", [(1, "x" * 4000)], "nvarchar 8000"), ("long", [(1, "x" * 4001)], "nvarchar -1"), ("many", many, "nvarchar 8000"), ("many and long", [(-1, "x" * 1500), *many], "nvarchar -1")):
        good, said, got = bring(rows)
        sizes = ask(f"select concat(count(*), ' ', sum(cast(datalength(t) as bigint))) from {table}") if good else ""
        if not good or got != kind or sizes != f"{len(rows)} {sum(2 * len(t) for _, t in rows)}":
            wrong[title] = (got, sizes, said[:300])
    good, said, got = bring([(1, "x" * 200)])
    ask(f"create index quick on {table} (t)")
    # The second one has 4,000 letters that take two places each. A row that never fits is left out, and only once.
    for title, late, more, count in (("one letter more", [*many, (200000, "ž" * 4001), (200001, "")], {}, 100502), ("wide letters", [*many, (200000, "\U0001f600" * 2001)], {}, 100501),
                                     ("beside a row that does not fit", [*many[:50], ("x", "no number"), *many[50:], (200000, "x" * 90000)], {"skip_bad_rows": "yes"}, 100501)):
        good, said, got = bring(late, **more)
        have = ask(f"select concat(count(*), ' ', max(datalength(t))) from {table}") if good else ""
        if not good or got != "nvarchar -1" or have != f"{count} {max(len(t.encode('utf-16-le')) for _, t in late)}" or ("1 did not fit" in said) != bool(more):
            wrong[f"late, {title}"] = (got, have, said[:300])
    good, said, got = bring([*many, (200000, "x" * 5000)], columns="id = id bigint\nt = t NVARCHAR(4000)")
    if not good or got != "nvarchar -1":
        wrong["late, in a column that somebody named"] = (got, said[:300])
    good, said, got = bring([*many, ("x", "no number"), (200000, "x" * 5000), ("y", "")])
    if good or got or "2 rows do not fit" not in said:
        wrong["late, and others that do not fit"] = (got, said[:300])
    return wrong


def main():
    name = sys.argv[1]
    port = lab.SERVERS[name][0]
    table = f"in_order_{os.getpid()}_test"

    def ask(sql):
        return lab.sqlserver(name, "-W", "-h", "-1", "-Q", "set nocount on; " + sql, database="bloodql_test").stdout.strip()

    wrong = {}
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        os.makedirs(f"{home}/config")
        with open(f"{home}/config/connections.toml", "w") as f:
            f.write(f'[[connection]]\nid = "it"\nname = "it"\nengine = "sqlserver"\nlabel = "local"\nchanges = "allow"\nagents = "ask"\nhost = "127.0.0.1"\nport = "{port}"\ndatabase = "bloodql_test"\nuser = "sa"\nencryption = "required"\npassword_from = "printf {lab.STRONG}"\n')
        person = arriving.Person(f"{home}/config")
        assert person.says
        agent = files.Agent(dict(os.environ, BLOODQL_HOME=f"{home}/config", XDG_CONFIG_HOME=f"{home}/xdg", HOME=home))
        odd, slow = {}, {}
        try:
            odd = limits(name, agent, home, ask, table)
            slow = fresh(name, agent, home, ask, table)
            for title, ids in orders().items():
                with open(f"{home}/rows.csv", "w", newline="", encoding="utf-8") as f:
                    out = csv.writer(f)
                    out.writerow(("id", "a", "t"))
                    out.writerows((i, i % 300, f"row {i} ž") for i in ids)
                for kind, columns in TABLES.items():
                    ask(f"drop table if exists {table}; create table {table} ({columns})")
                    good, said = agent.tool("import_file", connection="it", file=f"{home}/rows.csv", table=table, reason="Trying orders")
                    got = ask(f"select concat(count(*), ' ', sum(cast(id as bigint)), ' ', sum(cast(a as bigint)), ' ', sum(iif(t = concat(N'row ', id, N' ž'), 1, 0))) from {table}")
                    fits = len(set(ids)) == MANY or kind == "an order that repeats"
                    want = f"{MANY} {sum(ids)} {sum(i % 300 for i in ids)} {MANY}" if fits else "0"
                    if good != fits or got != want or (not fits and "1 row does not fit" not in said) or (not fits and "Line 170002" not in said):
                        wrong[f"{title}, {kind}"] = (got, want, said[:300])
        finally:
            ask(f"drop table if exists {table}")
            agent.run.stdin.close()
            agent.run.wait(20)
    files.check("MSSQL-53", "Rows in any order arrive in SQL Server as they are in the file", not wrong, wrong)
    files.check("MSSQL-56", "A value that a column of SQL Server cannot keep is refused and never changed", not odd, odd)
    files.check("MSSQL-58", "A new table gets text columns that are quick to load and keep every value", not slow, slow)
    sys.exit(files.failed != 0)


main()

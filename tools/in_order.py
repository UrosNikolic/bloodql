"""Imports files into tables of SQL Server that are ordered in several ways, with rows in order, out of it and twice, and
compares every row. tools/in_order.py NAME, where NAME is one of the lab's servers."""
import csv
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
        try:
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
    sys.exit(files.failed != 0)


main()

"""Every type that only MariaDB has goes into each other kind of database and back, through the program itself."""
import json
import os
import sqlite3
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import arriving
import files
import lab

T = "maria_kinds"
# A name, the type, two values of it, and since which version there is one.
KINDS = [
    ("uid", "uuid", "'123e4567-e89b-12d3-a456-426614174000'", "'ffffffff-ffff-ffff-ffff-ffffffffffff'", 107),
    ("four", "inet4", "'192.0.2.33'", "'0.0.0.0'", 1010),
    ("six", "inet6", "'2001:db8::ff00:42:8329'", "'::ffff:192.0.2.1'", 105),
    ("info", "json", """'{"a": [1, 2]}'""", "'null'", 100),
    ("spot", "vector(3)", "vec_fromtext('[1, 0.5, -2.25]')", "vec_fromtext('[0, 0, 0]')", 117),
    ("page", "xmltype", "'<a>1</a>'", "'<b/>'", 1203),
    ("mood", "enum('good','bad')", "'good'", "'bad'", 0),
    ("tags", "set('a','b')", "'a,b'", "''", 0),
    ("born", "year", "1999", "2026", 0),
    ("took", "time(6)", "'12:34:56.123456'", "'23:59:59.000000'", 0),
    ("flags", "bit(9)", "b'100000001'", "b'0'", 0),
    ("raw", "varbinary(8)", "x'00ff10'", "x''", 0),
    ("large", "bigint unsigned", "18446744073709551615", "0", 0),
    ("exact", "decimal(38,10)", "1234567890123456789012345678.0123456789", "-0.0000000001", 0),
    ("at", "timestamp(6)", "'2026-12-30 12:13:14.123456'", "'2001-02-03 04:05:06'", 0),
    ("word", "varchar(80) character set latin1", "'naïve'", "''", 0),
]
SERVERS = {"new": ("ma131", 1301), "middle": ("ma1011", 1011), "old": ("ma106", 106)}
OTHERS = ("postgres", "mysql", "clickhouse", "sqlserver", "sqlite")


def newer(since, version):
    """Whether a type of `since`, such as 107 for 10.7 and 1203 for 12.3, is in `version`."""
    def number(v):
        text = str(v)
        return (0, 0) if v == 0 else (int(text[:2]), int(text[2:] or 0))
    return number(since) <= number(version)


def main():
    wrong = {}
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = arriving.settle(home)
        with open(f"{home}/config/connections.toml", "a") as f:
            for name, (server, _) in SERVERS.items():
                f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "mysql"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\nhost = "127.0.0.1"\nport = "{lab.SERVERS[server][0]}"\ndatabase = "shop"\nuser = "root"\nencryption = "off"\n')
        sqlite3.connect(f"{home}/lab.db").execute("create table first (a)").connection.close()
        person = arriving.Person(f"{home}/config")
        agent = files.Agent(env)

        def ask(on, sql):
            good, text = agent.tool("run_query", connection=on, sql=sql)
            return json.loads(text)["rows"] if good else text

        def clean():
            for name, (server, _) in SERVERS.items():
                lab.mysql(server, "-e", "; ".join(f"drop table if exists {t}" for t in (T, f"{T}_there", f"{T}_back")))
            for kind in OTHERS:
                if kind != "sqlite":
                    files.server(kind, f"drop table if exists {T}_there;")
            lite = sqlite3.connect(f"{home}/lab.db")
            lite.execute(f"drop table if exists {T}_there")
            lite.close()

        try:
            clean()
            for name, (server, version) in SERVERS.items():
                have = [k for k in KINDS if newer(k[4], version)]
                made = f"create table {T} (id int primary key, " + ", ".join(f"{k[0]} {k[1]}" for k in have) + ") character set utf8mb4"
                rows = ", ".join(f"({i + 1}, " + ", ".join(k[2 + i] for k in have) + ")" for i in range(2)) + ", (3" + ", null" * len(have) + ")"
                lab.mysql(server, input=f"{made}; insert into {T} values {rows};")
                shown = ", ".join(f"hex({k[0]})" if k[0] in ("spot", "raw", "flags") else k[0] for k in have)
                was = ask(name, f"select {shown} from {T} order by id")
                for to in (*[other for other in SERVERS if other != name], *OTHERS):
                    if to == "sqlite":
                        # It has no whole numbers as large as this.
                        lab.mysql(server, "-e", f"update {T} set large = 9223372036854775807 where id = 1")
                        was = ask(name, f"select {shown} from {T} order by id")
                    good, said = agent.tool("copy_table", connection=name, table=T, to=to, into=f"{T}_there", reason="A test")
                    if not good:
                        wrong[f"{name} to {to}"] = said
                        continue
                    if to in SERVERS or to == "mysql":
                        types = {row[0]: row[1] for row in ask(to, f"select column_name, column_type from information_schema.columns where table_name = '{T}_there'")}
                        for k in have:
                            keeps = to in SERVERS and newer(k[4], SERVERS[to][1])
                            if keeps and k[0] not in ("info", "word") and types[k[0]].replace("year(4)", "year").replace("bigint(20)", "bigint") != k[1]:
                                wrong[f"{name} to {to} type of {k[0]}"] = types[k[0]]
                    lab.mysql(server, input=f"drop table if exists {T}_back; create table {T}_back like {T};")
                    back, why = agent.tool("copy_table", connection=to, table=f"{T}_there", to=name, into=f"{T}_back", reason="A test")
                    now = ask(name, f"select {shown} from {T}_back order by id") if back else why
                    if now != was:
                        wrong[f"{name} to {to} and back"] = [(k[0], x, y) for a, b in zip(was, now) for k, x, y in zip(have, a, b) if x != y] if back else why
                clean()
        finally:
            agent.run.stdin.close()
            agent.run.wait(20)
            clean()
    files.check("MARIA-08", "Types that only MariaDB has go everywhere and come back", not wrong, json.dumps(wrong, indent=1, ensure_ascii=False))
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())

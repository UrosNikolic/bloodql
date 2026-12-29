"""Copies whole schemas into Trino, out of it and inside of it through the program itself, and compares what arrived."""
import concurrent.futures
import json
import os
import sqlite3
import sys
import tempfile
import time
import urllib.request

import arriving
import files
import lab
import several

NAME = f"copies_{time.time_ns()}"
TABLES = several.TABLES
# What is behind Trino, and what the shop goes into from there.
PLACES = ("lake", "memory", "hive")
OTHERS = ("postgres", "mysql", "sqlite", "clickhouse")

MORE = """
create table lake.{s}.sorted (id bigint not null, at timestamp(6) with time zone, words array(varchar), box row(w integer, h double), note varchar comment 'it''s a note') comment 'Boxes' with (format = 'ORC', partitioning = array['month(at)'], sorted_by = array['id']);
insert into lake.{s}.sorted select x, timestamp '2026-01-01 00:00:00 UTC' + x * interval '1' day, array['a', null, cast(x as varchar)], row(cast(x as integer), x / 3e0), null from unnest(sequence(1, 200)) t(x);
create view lake.{s}.big_orders as select * from lake.{s}.orders where total > 500;
create view lake.{s}.bigger_orders as select * from lake.{s}.big_orders where total > 900;
create materialized view lake.{s}.totals as select customer, sum(total) as spent from lake.{s}.orders group by customer
"""


def ask(sql, database="lake/default"):
    """Runs one statement over HTTP and gives its rows."""
    catalog, _, schema = database.partition("/")
    head = {"X-Trino-User": "reader", "X-Trino-Catalog": catalog, "X-Trino-Schema": schema or "default"}
    call = urllib.request.Request(f"http://127.0.0.1:{lab.SERVERS['tr484'][0]}/v1/statement", sql.encode(), head)
    rows = []
    while True:
        with urllib.request.urlopen(call, timeout=60) as answer:
            said = json.load(answer)
        if "error" in said:
            raise RuntimeError(f"{said['error']['message']} in {sql[:200]}")
        rows += said.get("data", [])
        if "nextUri" not in said:
            return rows
        call = urllib.request.Request(said["nextUri"], headers=head)


def main():
    lab.up("tr484")
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = arriving.settle(home)
        arriving.Person(f"{home}/config")
        names = {}

        def connection(name, kind, database):
            port, user = {"postgres": (56419, "postgres"), "mysql": (56490, "root"), "clickhouse": (56426, "default"), "sqlite": (0, ""), "trino": (lab.SERVERS["tr484"][0] + 20, "reader")}[kind]
            # The helper has a connection of its own for every kind of database.
            name = f"the {name}"
            names[name] = (kind, database)
            where = f'file = "{database}"' if kind == "sqlite" else f'host = "127.0.0.1"\nport = "{port}"\ndatabase = "{database}"\nuser = "{user}"\nencryption = "{"required" if kind == "trino" else "off"}"'
            with open(f"{home}/config/connections.toml", "a") as f:
                f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "{kind}"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\n{where}\n\n')

        def tell(name, sql):
            kind, database = names[name]
            if kind == "trino":
                return "\n".join("|".join("" if c is None else str(c) for c in row) for row in ask(sql, database))
            if kind == "sqlite":
                with sqlite3.connect(database, timeout=20) as lite:
                    return "\n".join("|".join("" if c is None else str(c) for c in row) for row in lite.execute(sql))
            return several.server(kind, sql, database).replace("\t", "|")

        def counts(name):
            sign = "`" if names[name][0] in ("mysql", "clickhouse") else '"'
            return [int(tell(name, f"select count(*) from {sign}{t}{sign}")) for t in TABLES]

        def copy(source, target, **more):
            good, said = files.Agent(env).tool("copy_tables", connection=source, to=target, reason=f"{source} to {target}", **more)
            wrong = {}
            if not good or "could not be added" in said:
                wrong[f"{source} to {target}"] = said
            if good:
                if counts(source) != counts(target):
                    wrong[f"{source} to {target}, rows"] = (counts(source), counts(target))
                sums = [round(float(tell(n, "select sum(total) from orders")), 2) for n in (source, target)]
                if sums[0] != sums[1]:
                    wrong[f"{source} to {target}, total"] = sums
            return wrong

        def together(pairs):
            with concurrent.futures.ThreadPoolExecutor(3) as pool:
                wrong = {k: v for one in pool.map(lambda p: copy(*p), pairs) for k, v in one.items()}
            for title, about in wrong.items():
                print("     ", title, str(about)[:1500])
            return wrong

        def clear(kind):
            base = {"postgres": "postgres", "mysql": "", "clickhouse": ""}[kind]
            several.server(kind, f"drop database if exists {NAME}{' with (force)' if kind == 'postgres' else ''}", base)

        try:
            several.server("postgres", f"create database {NAME}_from", "postgres")
            connection("shop", "postgres", f"{NAME}_from")
            tell("the shop", several.SHOP["postgres"])
            for place in PLACES:
                ask(f"create schema {place}.{NAME}")
                connection(place, "trino", f"{place}/{NAME}")
            wrong = together([("the shop", f"the {place}") for place in PLACES])
            files.check("TRINO-19", "A whole shop goes into every kind of catalog behind Trino", not wrong, list(wrong))
            for kind in OTHERS:
                path = f"{home}/{NAME}.db"
                if kind == "sqlite":
                    open(path, "w").close()
                else:
                    several.server(kind, f"create database {NAME}", "postgres" if kind == "postgres" else "")
                connection(kind, kind, path if kind == "sqlite" else NAME)
            wrong = together([("the lake", f"the {kind}") for kind in OTHERS])
            files.check("TRINO-19", "It goes from Trino into every other database", not wrong, list(wrong))
            for sql in MORE.format(s=NAME).split(";\n"):
                ask(sql)
            ask(f"create schema lake.{NAME}_twin")
            connection("twin", "trino", f"lake/{NAME}_twin")
            wrong = copy("the lake", "the twin", everything="yes")
            for title, sql in {
                "views": "select count(*), sum(total) from bigger_orders",
                "materialized views": "select count(*), sum(spent) from totals",
                "nested": "select count(*), sum(box.w), sum(box.h), count_if(words[2] is null), max(at) from sorted",
            }.items():
                try:
                    if tell("the lake", sql) != tell("the twin", sql):
                        wrong[title] = (tell("the lake", sql), tell("the twin", sql))
                except RuntimeError as e:
                    wrong[title] = str(e)
            made = tell("the twin", "show create table sorted") if not wrong else ""
            if not wrong and not all(one in made for one in ("'ORC'", "month(at)", "sorted_by", "it''s a note", "'Boxes'")):
                wrong["options"] = made
            owns = [tell(n, f"select distinct regexp_extract(file_path, '^.*/{NAME}[a-z_]*/') from \"sorted$files\"") for n in ("the lake", "the twin")] if not wrong else [1, 2]
            if owns[0] == owns[1]:
                wrong["files"] = owns
            for title, about in wrong.items():
                print("     ", title, str(about)[:1500])
            files.check("TRINO-19", "A schema of a lake is copied with its views, notes and options, into files of its own", not wrong, list(wrong))
        finally:
            for place in [*PLACES, "twin"]:
                if f"the {place}" in names:
                    schema = names[f"the {place}"][1].replace("/", ".")
                    # Not every catalog drops what is in a schema along with it.
                    for (table, kind) in ask(f"select table_name, table_type from {schema.split('.')[0]}.information_schema.tables where table_schema = '{schema.split('.')[1]}'"):
                        for what in (["view", "materialized view"] if kind == "VIEW" else ["table", "materialized view"]):
                            try:
                                ask(f'drop {what} {schema}."{table}"')
                                break
                            except RuntimeError:
                                pass
                    ask(f"drop schema {schema}")
            for kind in OTHERS:
                if f"the {kind}" in names and kind != "sqlite":
                    clear(kind)
            several.server("postgres", f"drop database if exists {NAME}_from with (force)", "postgres")
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())

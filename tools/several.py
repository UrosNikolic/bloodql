"""Copies a whole shop between all these databases through the program itself, and compares what arrived."""
import concurrent.futures
import os
import re
import sqlite3
import subprocess
import sys
import tempfile

import arriving
import duck
import files
import lab

A, B = "several_a", "several_b"
KINDS = ("postgres", "mysql", "sqlite", "clickhouse", "duckdb")
FILES = {"sqlite": "db", "duckdb": "duckdb"}
TABLES = ("lines", "orders", "staff", "customers", "empty one", "days")

SHOP = {
    "postgres": r'''
create type mood as enum ('good', 'bad');
create sequence tickets start 500;
create function twice(n int) returns int language sql immutable as 'select n * 2';
create table customers (id bigint generated always as identity primary key, email varchar(80) not null unique, feels mood default 'good', extra jsonb, tags text[]);
create table staff (id serial primary key, name text not null, boss int references staff(id));
create table orders (shop int, nr int, customer bigint not null references customers(id) on delete cascade, total numeric(12,2) check (total >= 0), doubled numeric generated always as (total * 2) stored, placed timestamptz not null default now(), ticket int default nextval('tickets'), primary key (shop, nr));
create table lines (id bigint primary key, shop int, nr int, article text, amount int default twice(1), foreign key (shop, nr) references orders (shop, nr) on delete cascade);
create table "empty one" ("the key" int primary key, "a ""b""" text);
create table days (day date, n int);
create index by_day on orders (placed, shop); create index part on orders (nr) where total > 5; create index on lines (lower(article));
create view big_orders as select * from orders where total > 500;
create view bigger_orders as select * from big_orders where total > 900;
comment on table orders is 'What was sold';
insert into customers (email, extra, tags) select 'p' || i || '@x.io', '{"a": 1}', array['x','y'] from generate_series(1, 400) i;
insert into staff (name, boss) select 'S' || i, nullif(i / 3, 0) from generate_series(1, 30) i;
insert into orders (shop, nr, customer, total) select i % 3, i, i % 400 + 1, i / 4.0 from generate_series(1, 5000) i;
insert into lines (id, shop, nr, article) select i, (i % 5000 + 1) % 3, i % 5000 + 1, 'it''s ' || i from generate_series(1, 12000) i;
insert into days select '2026-01-01'::date + i, i from generate_series(1, 20) i;
''',
    "mysql": r'''
create table customers (id bigint auto_increment primary key, email varchar(80) not null unique, feels enum('good','bad') default 'good', extra json, tags text);
create table staff (id int auto_increment primary key, name varchar(100) not null, boss int, foreign key (boss) references staff(id));
create table orders (shop int, nr int, customer bigint not null, total decimal(12,2) check (total >= 0), doubled decimal(14,2) generated always as (total * 2) stored, placed datetime(6) not null default current_timestamp(6), ticket int default 5, primary key (shop, nr), key by_day (placed, shop), foreign key (customer) references customers(id) on delete cascade) comment 'What was sold';
create table `lines` (id bigint primary key, shop int, nr int, article varchar(200), amount int default 2, key words (article(10)), foreign key (shop, nr) references orders (shop, nr) on delete cascade);
create table `empty one` (`the key` int primary key, `a "b"` text);
create table days (day date, n int);
create view big_orders as select * from orders where total > 500;
create view bigger_orders as select * from big_orders where total > 900;
set session cte_max_recursion_depth = 20000;
insert into customers (email, extra, tags) with recursive c(i) as (select 1 union all select i + 1 from c where i < 400) select concat('p', i, '@x.io'), '{"a": 1}', 'x' from c;
insert into staff (id, name, boss) values (1, 'S1', null), (2, 'S2', 1), (3, 'S3', 1), (4, 'S4', 2);
insert into orders (shop, nr, customer, total) with recursive c(i) as (select 1 union all select i + 1 from c where i < 5000) select i % 3, i, i % 400 + 1, i / 4 from c;
insert into `lines` (id, shop, nr, article) with recursive c(i) as (select 1 union all select i + 1 from c where i < 12000) select i, (i % 5000 + 1) % 3, i % 5000 + 1, concat('it''s ', i) from c;
insert into days with recursive c(i) as (select 1 union all select i + 1 from c where i < 20) select date_add('2026-01-01', interval i day), i from c;
''',
    "sqlite": r'''
create table customers (id integer primary key, email text not null unique, feels text default 'good', extra json, tags text);
create table staff (id integer primary key, name text not null, boss int references staff(id));
create table orders (shop int, nr int, customer bigint not null references customers(id) on delete cascade, total numeric check (total >= 0), doubled numeric generated always as (total * 2) stored, placed datetime not null default current_timestamp, ticket int default 5, primary key (shop, nr));
create table lines (id bigint primary key, shop int, nr int, article text, amount int default 2, foreign key (shop, nr) references orders (shop, nr) on delete cascade);
create table "empty one" ("the key" int primary key, "a ""b""" text);
create table days (day date, n int);
create index by_day on orders (placed, shop); create index part on orders (nr) where total > 5;
create view big_orders as select * from orders where total > 500;
create view bigger_orders as select * from big_orders where total > 900;
with recursive c(i) as (select 1 union all select i + 1 from c where i < 400) insert into customers (email, extra, tags) select 'p' || i || '@x.io', '{"a": 1}', 'x' from c;
with recursive c(i) as (select 1 union all select i + 1 from c where i < 30) insert into staff (name, boss) select 'S' || i, nullif(i / 3, 0) from c;
with recursive c(i) as (select 1 union all select i + 1 from c where i < 5000) insert into orders (shop, nr, customer, total) select i % 3, i, i % 400 + 1, i / 4.0 from c;
with recursive c(i) as (select 1 union all select i + 1 from c where i < 12000) insert into lines (id, shop, nr, article) select i, (i % 5000 + 1) % 3, i % 5000 + 1, 'it''s ' || i from c;
with recursive c(i) as (select 1 union all select i + 1 from c where i < 20) insert into days select date('2026-01-01', '+' || i || ' day'), i from c;
''',
    "duckdb": r'''
create type mood as enum ('good', 'bad');
create sequence people; create sequence tickets start 500;
create macro twice(n) as n * 2;
create table customers (id bigint primary key default nextval('people'), email varchar not null unique, feels mood default 'good', extra json, tags varchar[]);
create table staff (id integer primary key, name varchar not null, boss integer);
create table orders (shop integer, nr integer, customer bigint not null references customers(id), total decimal(12,2) check (total >= 0), doubled decimal(14,2) generated always as (total * 2), placed timestamptz not null default now(), ticket integer default nextval('tickets'), primary key (shop, nr));
create table lines (id bigint primary key, shop integer, nr integer, article varchar, amount integer default (twice(1)), foreign key (shop, nr) references orders (shop, nr));
create table "empty one" ("the key" integer primary key, "a ""b""" varchar);
create table days (day date, n integer);
create index by_day on orders (placed, shop); create index low on lines ((lower(article)));
create view big_orders as select * from orders where total > 500;
create view bigger_orders as select * from big_orders where total > 900;
comment on table orders is 'What was sold';
insert into customers (email, extra, tags) select 'p' || i || '@x.io', '{"a": 1}', ['x','y'] from range(1, 401) t(i);
insert into staff select i, 'S' || i, nullif(i // 3, 0) from range(1, 31) t(i);
insert into orders (shop, nr, customer, total) select i % 3, i, i % 400 + 1, i / 4.0 from range(1, 5001) t(i);
insert into lines (id, shop, nr, article) select i, (i % 5000 + 1) % 3, i % 5000 + 1, 'it''s ' || i from range(1, 12001) t(i);
insert into days select date '2026-01-01' + i::integer, i from range(1, 21) t(i);
''',
    "clickhouse": r'''
create table customers (id Int64, email String, feels LowCardinality(String), extra String, tags Array(String)) engine = MergeTree order by id;
create table staff (id Int32, name String, boss Nullable(Int32)) engine = MergeTree order by id;
create table orders (shop Int32, nr Int32, customer Int64, total Decimal(12,2), placed DateTime64(6), ticket Nullable(Int32), index by_customer customer type minmax granularity 4) engine = MergeTree partition by shop order by (shop, nr);
create table lines (id Int64, shop Int32, nr Int32, article String, amount Int32) engine = MergeTree order by id;
create table `empty one` (`the key` Int32, `a "b"` Nullable(String)) engine = MergeTree order by `the key`;
create table days (day Date, n Int32) engine = MergeTree order by day;
create view big_orders as select * from orders where total > 500;
create view bigger_orders as select * from big_orders where total > 900;
insert into customers select number + 1, concat('p', toString(number), '@x.io'), 'good', '{"a": 1}', ['x', 'y'] from numbers(400);
insert into staff select number + 1, 'S', null from numbers(30);
insert into orders select number % 3, number, number % 400 + 1, number / 4, now64(6), 5 from numbers(5000);
insert into lines select number, number % 3, number % 5000, concat('it''s ', toString(number)), 2 from numbers(12000);
insert into days select toDate('2026-01-01') + number, number from numbers(20);
''',
}


HARD = """
create schema hard;
create table hard.events (id int, at date not null, kind text, primary key (id, at, kind)) partition by range (at);
create table hard.events_old partition of hard.events for values from ('2020-01-01') to ('2026-01-01');
create table hard.events_new partition of hard.events for values from ('2026-01-01') to ('2030-01-01') partition by list (kind);
create table hard."events new a" partition of hard.events_new for values in ('a');
create table hard.events_new_b partition of hard.events_new for values in ('b');
create table hard.events_rest partition of hard.events default;
create index on hard.events (kind);
create view hard.busy as select kind, count(*) from hard.events group by 1;
insert into hard.events select i, '2025-01-01'::date + i % 700, case when i % 2 = 0 then 'a' else 'b' end from generate_series(1, 3000) i;
create table hard.hens (id int primary key, best int);
create table hard.eggs (id int primary key, hen int references hard.hens(id));
insert into hard.hens select i, i from generate_series(1, 50) i;
insert into hard.eggs select i, i from generate_series(1, 50) i;
alter table hard.hens add foreign key (best) references hard.eggs(id);
"""


def server(kind, sql, database):
    """Like the one in files.py, in a database of its own."""
    asks = {
        "postgres": [lab.PG, "psql", "-XqAt", "-v", "ON_ERROR_STOP=1", "-U", "postgres", "-d", database],
        "mysql": [lab.MY, lab.MY_CLIENT, "-N", "-uroot", f"-p{lab.PASSWORD}", "--default-character-set=utf8mb4", *([database] if database else [])],
        "clickhouse": ["ch26", "clickhouse", "client", "--password", lab.PASSWORD, "--multiquery", *(["-d", database] if database else [])],
    }[kind]
    sql = lab.words(sql) if kind == "postgres" else lab.my_words(sql) if kind == "mysql" else sql
    done = subprocess.run(["docker", "exec", "-i", lab.ours(asks[0]), *asks[1:]], input=sql, capture_output=True, text=True)
    if done.returncode != 0:
        raise RuntimeError(f"{kind}: {done.stderr[-600:]}")
    return done.stdout.strip()


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = arriving.settle(home)
        person = arriving.Person(f"{home}/config")
        names = [f"{k} {one}" for k in KINDS for one in ("from", *(f"to{i}" for i in range(len(KINDS))))]

        def place(name):
            """Every copy has a database of its own, so all of them can run at once."""
            return name.replace(" ", "_") + "_several"

        def tell(name, sql):
            kind = name.split()[0]
            if kind == "duckdb":
                return "\n".join("|".join("" if c is None else c for c in r) for r in duck.ask(f"{home}/{place(name)}.duckdb", sql))
            if kind != "sqlite":
                return server(kind, sql, place(name))
            lite = sqlite3.connect(f"{home}/{place(name)}.db", timeout=20)
            try:
                if sql.lstrip().startswith(("select", "with")) and ";" not in sql:
                    return "\n".join("|".join("" if c is None else str(c) for c in r) for r in lite.execute(sql))
                lite.executescript(sql)
                lite.commit()
            finally:
                lite.close()

        def remake(name, gone=False):
            kind = name.split()[0]
            if kind in FILES:
                # The program opens files that are there, and an empty one is a database without tables.
                open(f"{home}/{place(name)}.{FILES[kind]}", "w").close()
                if kind == "duckdb":
                    os.remove(f"{home}/{place(name)}.duckdb")
                    tell(name, "checkpoint")
                return
            base = {"postgres": "postgres", "mysql": "", "clickhouse": ""}[kind]
            server(kind, f"drop database if exists {place(name)}{' with (force)' if kind == 'postgres' else ''}", base)
            if not gone:
                server(kind, f"create database {place(name)}", base)

        with open(f"{home}/config/connections.toml", "w") as f:
            for name in names:
                kind = name.split()[0]
                port, user = {"postgres": (lab.PG_PORT, "postgres"), "mysql": (lab.MY_PORT, "root"), "clickhouse": (56426, "default"), "sqlite": (0, ""), "duckdb": (0, "")}[kind]
                f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "{kind}"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\n')
                f.write(f'file = "{home}/{place(name)}.{FILES[kind]}"\n\n' if kind in FILES else f'host = "127.0.0.1"\nport = "{port}"\ndatabase = "{place(name)}"\nuser = "{user}"\nencryption = "off"\n\n')

        def quoted(kind, name):
            return f"`{name}`" if kind in ("mysql", "clickhouse") else f'"{name}"'

        def counts(name):
            kind = name.split()[0]
            return [int(tell(name, f"select count(*) from {quoted(kind, t)}")) for t in TABLES]

        ASK = {
            "links": {"postgres": "select count(*) from pg_constraint where contype = 'f'", "mysql": "select count(*) from information_schema.referential_constraints where constraint_schema = database()",
                      "duckdb": "select count(*) from duckdb_constraints() where constraint_type = 'FOREIGN KEY'",
                      "sqlite": "select count(distinct m.name || f.id) from sqlite_schema m join pragma_foreign_key_list(m.name) f where m.type = 'table'"},
            "indexes": {"postgres": "select string_agg(indexname, ',' order by indexname) from pg_indexes where schemaname = 'public'", "mysql": "select group_concat(distinct concat(table_name, '.', index_name) order by 1) from information_schema.statistics where table_schema = database()",
                        "duckdb": "select string_agg(index_name, ',' order by index_name) from duckdb_indexes()",
                        "sqlite": "select group_concat(name, ',') from (select name from sqlite_schema where type = 'index' order by name)"},
        }

        def copy(a, b, i):
            wrong = {}
            source, target = f"{a} from", f"{b} to{i}"
            everything = a == b
            good, said = files.Agent(env).tool("copy_tables", connection=source, to=target, reason=f"{a} to {b}", **({"everything": "yes"} if everything else {}))
            title = f"{a} to {b}"
            if not good or "could not be added" in said:
                wrong[title] = said
                if not good:
                    return wrong
            if counts(source) != counts(target):
                wrong[f"{title} rows"] = (counts(source), counts(target))
            total = [round(float(tell(n, "select sum(total) from orders")), 2) for n in (source, target)]
            if total[0] != total[1]:
                wrong[f"{title} total"] = total
            if b in ASK["links"] and a in ASK["links"]:
                links = [int(tell(n, ASK["links"][n.split()[0]])) for n in (source, target)]
                # DuckDB takes no link of a table to itself while its rows come in, and the shop there has none.
                if links != [2 if a == "duckdb" else 3, 2 if "duckdb" in (a, b) else 3]:
                    wrong[f"{title} links"] = links
                found = tell(target, ASK["indexes"][b])
                if "by_day" not in found:
                    wrong[f"{title} indexes"] = found
            if a == b:
                if tell(source, "select count(*) from bigger_orders") != tell(target, "select count(*) from bigger_orders"):
                    wrong[f"{title} views"] = "differ"
                if a in ASK["indexes"] and tell(source, ASK["indexes"][a]) != tell(target, ASK["indexes"][a]):
                    wrong[f"{title} all indexes"] = (tell(source, ASK["indexes"][a]), tell(target, ASK["indexes"][a]))
            # A new row gets a number of its own, and a link holds.
            if a == b and a in ("postgres", "mysql", "duckdb"):
                tell(target, "insert into customers (email) values ('new@x.io')")
                if a != "duckdb":
                    tell(target, "delete from customers where id = 5")
            if title == "postgres to postgres":
                # A serial column goes on counting and still owns its counter, and one that nobody owns stands where it stood.
                tell(target, "insert into staff (name) values ('new')")
                after = [tell(target, "select max(id) from staff"), tell(target, "select nextval('tickets')"), tell(target, "select pg_get_serial_sequence('staff', 'id')")]
                tell(target, "delete from staff where id = 31")
                if after != ["31", str(int(tell(source, "select last_value from tickets")) + 1), "public.staff_id_seq"]:
                    wrong[f"{title} counters"] = after
                if tell(source, "select count(*) from orders where customer = 5") == "0" or tell(target, "select count(*) from orders where customer = 5") != "0":
                    wrong[f"{title} cascade"] = "not"
            return wrong

        # `duckdb` as the first word on the line only tries the pairs that have to do with it.
        only = sys.argv[1] if len(sys.argv) > 1 else ""

        try:
            with concurrent.futures.ThreadPoolExecutor(4) as pool:
                list(pool.map(lambda k: [remake(n) for n in names if n.startswith(k)], KINDS))
                list(pool.map(lambda k: tell(f"{k} from", SHOP[k]), KINDS))
                pairs = [(a, b, KINDS.index(a)) for a in KINDS for b in KINDS if not only or only in (a, b)]
                wrong = {k: v for one in pool.map(lambda p: copy(*p), pairs) for k, v in one.items()}
            for title, about in wrong.items():
                print("     ", title, str(about)[:900])
            files.check("MOVE-03", "A whole shop goes from every database into every other one, with its links and indexes", not wrong, list(wrong))
            if only:
                return 1 if files.failed else 0
            # Again into the same place, where everything is there already.
            agent, wrong = files.Agent(env), {}
            before = counts("postgres to0")
            good, said = agent.tool("copy_tables", connection="postgres from", to="postgres to0", reason="Again")
            if good or "Nothing was copied" not in said or counts("postgres to0") != before:
                wrong["refused"] = (good, said)
            good, said = agent.tool("copy_tables", connection="postgres from", to="postgres to0", reason="Again", tables="customers, staff, orders, lines, empty one", rows_already_there="update")
            if not good or counts("postgres to0")[:5] != [12000, 5000, 30, 401, 0]:
                wrong["updated"] = (said, counts("postgres to0"))
            good, said = agent.tool("copy_tables", connection="postgres from", to="sqlite to0", tables="orders, nothing", reason="Wrong")
            if good or "no table called nothing" not in said:
                wrong["unknown"] = said
            person.says = False
            remake("mysql to1")
            good, said = agent.tool("copy_tables", connection="mysql from", to="mysql to1", reason="No")
            if good or server("mysql", "show tables", place("mysql to1")) != "":
                wrong["no"] = said
            files.check("MOVE-04", "Tables that are there are filled the way somebody says, and nothing happens without a yes", not wrong, wrong)
            if lab.PG in ("pg94", "pg95", "pg96", "pg10"):
                # A table in parts has no key of its own there, or there is no such table at all.
                return 1 if files.failed else 0
            # Tables in parts, and two that point at each other, from a schema into another one of a different name.
            person.says, wrong = True, {}
            tell("postgres to2", HARD)
            remake("postgres to3"), remake("mysql to3"), remake("sqlite to3")
            tell("postgres to3", "create schema old")
            for target, more in (("postgres to3", {"into_schema": "old", "everything": "yes"}), ("mysql to3", {}), ("sqlite to3", {})):
                good, said = agent.tool("copy_tables", connection="postgres to2", to=target, schema="hard", reason="Hard ones", **more)
                at = "old." if target.startswith("postgres") else ""
                got = tell(target, f"select (select count(*) from {at}events), (select count(*) from {at}hens), (select count(*) from {at}eggs)") if good else ""
                if not good or "could not be added" in said or got.replace("\t", "|") != "3000|50|50":
                    wrong[target] = (said, got)
            if not wrong:
                parts = tell("postgres to3", "select count(*) from pg_inherits i join pg_class c on c.oid = i.inhrelid where c.relkind in ('r', 'p') and c.relnamespace = 'old'::regnamespace")
                if parts != "5" or tell("postgres to3", "select count(*) from old.busy") != tell("postgres to2", "select count(*) from hard.busy"):
                    wrong["parts"] = parts
            remake("sqlite to2"), remake("sqlite to3")
            tell("sqlite to2", "pragma foreign_keys = off; create table hens (id int primary key); create table eggs (id int primary key, hen int references hens(id)); insert into eggs values (1, 7);")
            good, said = agent.tool("copy_tables", connection="sqlite to2", to="sqlite to3", reason="Loose ends")
            if not good or "point at rows that did not come along" not in said or tell("sqlite to3", "select count(*) from eggs") != "1":
                wrong["loose"] = said
            # Once more over what is there, with its view, says nothing about the view.
            good, said = agent.tool("copy_tables", connection="postgres to2", to="postgres to3", schema="hard", into_schema="old", everything="yes", rows_already_there="leave", reason="Again")
            if not good or "could not be added" in said:
                wrong["again"] = said
            remake("postgres to3")
            good, said = agent.tool("copy_tables", connection="postgres from", to="postgres to3", tables="orders, lines", reason="Not all")
            if not good or "could not be added" in said or tell("postgres to3", ASK["links"]["postgres"]) != "1":
                wrong["some"] = said
            files.check("MOVE-06", "Tables in parts and tables that point at each other arrive whole", not wrong, wrong)
        finally:
            for name in names:
                remake(name, gone=True)
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())

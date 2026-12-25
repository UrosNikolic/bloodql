"""Imports files whose rows are partly in the table already, into every database, through the program itself.

`--large N` does it with N rows and says how long it takes."""
import concurrent.futures
import os
import re
import sqlite3
import sys
import tempfile
import time

import arriving
import files

T = "matching_lab"
KINDS = ("postgres", "mysql", "sqlite")
CREATE = {
    "postgres": "create table {t} (id bigint generated always as identity primary key, sku varchar(20) unique, name text not null, price numeric(12,2), seen int not null default 7, twice numeric generated always as (price * 2) stored)",
    "mysql": "create table {t} (id bigint auto_increment primary key, sku varchar(20) unique, name varchar(200) not null, price decimal(12,2), seen int not null default 7, twice decimal(14,2) generated always as (price * 2))",
    "sqlite": "create table {t} (id integer primary key, sku text unique, name text not null, price numeric, seen int not null default 7, twice generated always as (price * 2))",
}


def numbers(text):
    return [int(n.replace(",", "")) for n in re.findall(r"\d[\d,]*", text)]


def main():
    large = int(sys.argv[sys.argv.index("--large") + 1]) if "--large" in sys.argv else 0
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = arriving.settle(home)
        # Fresh memory is full of the digit 6 on Linux, so a number that is read past its end is wrong every time.
        env["MALLOC_PERTURB_"] = "201"
        person = arriving.Person(f"{home}/config")
        agents = {kind: files.Agent(env) for kind in (*KINDS, "clickhouse")}

        def tell(kind, sql):
            if kind != "sqlite":
                return files.server(kind, sql + ";")
            lite = sqlite3.connect(f"{home}/lab.db", timeout=20)
            lite.executescript(sql)
            lite.commit()
            lite.close()

        def rows(kind, sql):
            """The answer as text without quotes, which every engine writes alike."""
            said = agents[kind].tool("run_query", connection=kind, sql=sql)[1]
            found = re.search(r'"rows":\s*(\[.*?\]\])', said, re.S)
            return re.sub(r'["\s]', "", found.group(1)) if found else said

        def write(kind, name, text):
            path = f"{home}/{kind}_{name}.csv"
            with open(path, "w") as f:
                f.write(text)
            return path

        def bring(kind, path, **more):
            good, said = agents[kind].tool("import_file", connection=kind, file=path, table=T, reason=f"A test of {kind}", **more)
            seen = [r for r in person.seen if r["connection"] == kind]
            return good, said, seen[-1]["settings"] if seen else ""

        def fill(kind, n):
            tell(kind, f"drop table if exists {T}")
            tell(kind, CREATE[kind].format(t=T))
            values = {"postgres": f"select 'S' || i, 'name ' || i, i from generate_series(1, {n}) i",
                      "mysql": f"with recursive d as (select 0 as i union all select i + 1 from d where i < 9) select concat('S', n), concat('name ', n), n from (select 1 + a.i + 10*b.i + 100*c.i + 1000*e.i + 10000*f.i + 100000*g.i as n from d a, d b, d c, d e, d f, d g) x where n <= {n} order by n",
                      "sqlite": f"with recursive c(i) as (select 1 union all select i + 1 from c where i < {n}) select 'S' || i, 'name ' || i, i from c"}[kind]
            tell(kind, f"insert into {T} (sku, name, price) {values}")

        def small(kind):
            wrong = {}

            def want(title, good, *about):
                if not good:
                    wrong[f"{kind} {title}"] = about

            total = f"select count(*), sum(price), min(name), sum(seen) from {T}"
            fill(kind, 3000)
            before = rows(kind, total)

            # Only an id and a price, although a new row would need a name.
            prices = write(kind, "prices", "id,price\n" + "".join(f"{i},{i}.5\n" for i in range(1, 2001)))
            good, said, seen = bring(kind, prices, rows_already_there="update")
            want("prices", good and numbers(said)[:2] == [0, 2000], said)
            want("prices are shown before", "Matched by id. 2,000 rows that are there get new values, and 0 are new" in seen, seen)
            got = rows(kind, f"select price, name, seen, twice from {T} where id in (1, 2000, 2001) order by id")
            want("prices are in and the rest stays", re.fullmatch(r"\[\[1\.50?,name1,7,3(\.0+)?\],\[2000\.50?,name2000,7,4001(\.0+)?\],\[2001(\.00)?,name2001,7,4002(\.0+)?\]\]", got), got)

            # Known rows, new rows, and a key that comes twice.
            fill(kind, 3000)
            both = "sku,name,price\n" + "".join(f"S{i},better {i},{i * 2}\n" for i in range(2901, 3101)) + "S3100,the last,9\n"
            mixed = write(kind, "mixed", both)
            good, said, seen = bring(kind, mixed, rows_already_there="update")
            want("another key", good and "Matched by sku. 100 rows that are there get new values, and 100 are new" in seen, said, seen)
            got = rows(kind, f"select count(*), sum(case when name like 'better%' then 1 else 0 end), max(case when sku = 'S3100' then name end), max(case when sku = 'S1' then name end) from {T}")
            want("the last one counts", got == "[[3100,199,thelast,name1]]", got, said)
            want("the words after it", good and numbers(said)[0] == 100, said)

            # The same file once more, and what is there stays.
            fill(kind, 3000)
            good, said, seen = bring(kind, mixed, rows_already_there="leave")
            got = rows(kind, f"select count(*), sum(case when name like 'better%' then 1 else 0 end), max(case when sku = 'S3100' then name end), max(case when sku = 'S3000' then name end) from {T}")
            want("left alone", good and got == "[[3100,100,better3100,name3000]]" and "stay as they are" in seen and numbers(said)[0] == 100, got, said, seen)

            # Nobody says anything, so it is a mistake and all of it goes back.
            fill(kind, 3000)
            before = rows(kind, total)
            good, said, _ = bring(kind, mixed)
            want("refused", not good and rows(kind, total) == before, said)

            # New rows that lack a name do not fit. The others are changed only when somebody says so.
            poor = write(kind, "poor", "id,price\n1,100\n2,200\n9001,5\n3,300\n9002,6\n")
            good, said, _ = bring(kind, poor, rows_already_there="update")
            want("a row that does not fit takes all back", not good and rows(kind, total) == before and "4" in said and "6" in said, said, rows(kind, total))
            good, said, _ = bring(kind, poor, rows_already_there="update", skip_bad_rows="yes")
            got = rows(kind, f"select count(*), sum(case when id < 4 then price else 0 end) from {T}")
            want("or stays out", good and re.fullmatch(r"\[\[3000,600(\.00)?\]\]", got) and "2 did not fit" in said, said, got)

            # A key without a value never is the same as another one.
            empty = write(kind, "empty", "sku,name\n,nobody\n,nobody\nS5,five\n")
            good, said, seen = bring(kind, empty, rows_already_there="update")
            want("keys without a value", good and "1 row that is there gets new values, and 2 are new" in seen and rows(kind, f"select count(*) from {T} where name = 'nobody'") == "[[2]]", said, seen)

            # Two columns, odd names, and a table that holds nothing else.
            q = "`" if kind == "mysql" else '"'
            tell(kind, f"drop table if exists {T}")
            tell(kind, f"create table {T} ({q}Order #{q} int, {q}line @{q} int, {q}a,b{q} varchar(20), primary key ({q}Order #{q}, {q}line @{q}))")
            tell(kind, f"insert into {T} values (1, 1, 'old'), (1, 2, 'old')")
            odd = write(kind, "odd", 'Order #,line @,"a,b"\n1,2,new\n2,1,new\n')
            good, said, seen = bring(kind, odd, rows_already_there="update")
            got = rows(kind, f"select * from {T} order by 1, 2")
            want("two columns and odd names", good and got == "[[1,1,old],[1,2,new],[2,1,new]]", said, got, seen)
            keys = write(kind, "keys", "Order #,line @\n1,2\n7,7\n")
            good, said, _ = bring(kind, keys, rows_already_there="update")
            want("nothing but the key", good and rows(kind, f"select count(*) from {T}") == "[[4]]", said)

            # What cannot work says why.
            nokey = write(kind, "nokey", '"a,b"\nx\n')
            good, said, _ = bring(kind, nokey, rows_already_there="update")
            want("without a key", not good and "no column for a primary key" in said, said)
            good, said, _ = bring(kind, odd, rows_already_there="update", matched_by="a,b")
            want("a key that is none", not good and "No primary key or unique index" in said, said)
            left = {"postgres": "select count(*) from pg_class where relname = 'bloodql_rows'", "mysql": "select count(*) from information_schema.tables where table_name = 'bloodql_rows'", "sqlite": "select count(*) from sqlite_master where name = 'bloodql_rows'"}[kind]
            want("nothing is left behind", rows(kind, left) == "[[0]]", rows(kind, left))
            return wrong

        def big(kind, n, before=0):
            fill(kind, n)
            path = write(kind, "big", "sku,name,price\n" + "".join(f"S{i},better {i},{i % 1000}\n" for i in range(n // 2, n // 2 + n)))
            began = time.monotonic()
            good, said, seen = bring(kind, path, rows_already_there="update")
            took = time.monotonic() - began
            fine = good and rows(kind, f"select count(*) from {T}") == f"[[{n // 2 + n - 1}]]"
            # A server on a busy disk may stop for seconds, even for an empty table. Only slowness gets a second try, never a wrong result.
            if fine and took >= 5 + n / 15000 and not before:
                return big(kind, n, took)
            tried = f", on a second try after {before:.1f} s" if before else ""
            files.check("IMPORT-14", f"{kind}, {n:,} rows of which half are there, counted and brought in within {took:.1f} s{tried}", fine and took < 5 + n / 15000, (said, seen))

        try:
            with concurrent.futures.ThreadPoolExecutor(3) as pool:
                wrong = {k: v for one in pool.map(small, KINDS) for k, v in one.items()}
            tell("clickhouse", f"drop table if exists {T}")
            tell("clickhouse", f"create table {T} (id Int64, n Int64) engine = MergeTree order by id")
            good, said, _ = bring("clickhouse", write("clickhouse", "some", "id,n\n1,2\n"), rows_already_there="update")
            if good or "ClickHouse has no keys" not in said:
                wrong["clickhouse"] = said
            # From each database into the next one, where half of the rows are there.
            for a, b in (("postgres", "mysql"), ("mysql", "sqlite"), ("sqlite", "postgres"), ("clickhouse", "postgres"), ("sqlite", "sqlite")):
                source = f"{T}_from"
                tell(a, f"drop table if exists {source}")
                if a == "clickhouse":
                    tell(a, f"create table {source} engine = MergeTree order by sku as select concat('S', toString(number)) as sku, concat('from ', toString(number)) as name from numbers(501, 1000)")
                else:
                    tell(a, f"create table {source} (sku varchar(20) primary key, name varchar(50))")
                    tell(a, {"postgres": f"insert into {source} select 'S' || i, 'from ' || i from generate_series(501, 1500) i",
                             "mysql": f"set session cte_max_recursion_depth = 5000; insert into {source} with recursive c(i) as (select 501 union all select i + 1 from c where i < 1500) select concat('S', i), concat('from ', i) from c",
                             "sqlite": f"with recursive c(i) as (select 501 union all select i + 1 from c where i < 1500) insert into {source} select 'S' || i, 'from ' || i from c"}[a])
                for way, changed in (("leave", 0), ("update", 500)):
                    fill(b, 1000)
                    good, said = agents[a].tool("copy_table", connection=a, table=source, to=b, into=T, reason="A test", rows_already_there=way)
                    got = rows(b, f"select count(*), sum(case when name like 'from%' then 1 else 0 end), sum(seen) from {T}")
                    seen = person.seen[-1]["settings"]
                    if not good or got != f"[[1500,{500 + changed},10500]]" or "Matched by sku. 500 rows" not in seen or "500 are new" not in seen:
                        wrong[f"copy {a} to {b} {way}"] = (said, got, seen[-200:])
                tell(a, f"drop table if exists {source}")
            files.check("IMPORT-13", "Rows that are there already are changed, left alone or refused, as somebody says", not wrong, wrong)
            for kind in KINDS:
                big(kind, large or 60000)
        finally:
            for one in agents.values():
                one.run.stdin.close()
                one.run.wait(20)
            for kind in agents:
                tell(kind, f"drop table if exists {T}")
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())

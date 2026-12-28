"""Copies tables out of Convex into every other database and back again, through the program itself, and compares the documents."""

import base64, datetime, json, math, os, sqlite3, struct, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
from seed import *

import arriving, files, lab

S = server()
bad = 0
HOME = tempfile.mkdtemp(prefix="bloodql-", dir=os.environ.get("BLOODQL_FOLDER"))
KINDS = ("postgres", "mysql", "clickhouse", "sqlite", "sqlserver")
MADE = "bql_from_convex"


def ok(what, cond, more=""):
    global bad
    bad += not cond
    print("ok " if cond else "BAD", what, "" if cond else str(more)[:1200], flush=True)


def tell(kind, sql):
    if kind != "sqlite":
        return files.server(kind, sql + ";").strip()
    lite = sqlite3.connect(f"{HOME}/lab.db", timeout=20)
    try:
        if sql.startswith("select"):
            return "\n".join("|".join("" if c is None else str(c) for c in r) for r in lite.execute(sql))
        lite.executescript(sql)
        lite.commit()
    finally:
        lite.close()


def plain(v, kind):
    """A value the way it can be after a stay in another database. What is null there is gone, and int64 are numbers inside of JSON."""
    if isinstance(v, dict):
        if len(v) == 1:
            k, x = next(iter(v.items()))
            if k == "$integer":
                return float(x if x.lstrip("-").isdigit() else int.from_bytes(base64.b64decode(x), "little", signed=True))
            if k == "$float":
                x = real_of(x)
                return x if math.isfinite(x) else str(x)
            if k == "$bytes":
                return "x'" + base64.b64decode(x).hex() + "'"
        return {k: plain(x, kind) for k, x in v.items() if x is not None}
    if isinstance(v, list):
        return [plain(x, kind) for x in v]
    if isinstance(v, bool) or v is None:
        return v
    return float(v) if isinstance(v, (int, float)) else v


def real_of(x):
    return struct.unpack("<d", base64.b64decode(x))[0]


def same(was, now, kind):
    """Databases without a type for JSON give a text back that has it."""
    a, b = plain(was, kind), plain(now, kind)
    if a == b:
        return True
    # SQL Server and MySQL have no word for these numbers, and JSON has none either, so they are texts then.
    if isinstance(a, str) and isinstance(b, str) and a in ("nan", "inf", "-inf"):
        return b.lower().replace("infinity", "inf") == a
    if isinstance(b, str) and not isinstance(a, str):
        try:
            return plain(json.loads(b), kind) == a or str(a) == b
        except ValueError:
            return b.lower().replace("infinity", "inf") == str(a).lower()
    if isinstance(a, bool) and isinstance(b, float):
        return float(a) == b
    if isinstance(a, float) and isinstance(b, float):
        return math.isclose(a, b, rel_tol=1e-15) or (math.isnan(a) and math.isnan(b))
    if isinstance(a, (list, dict)) and isinstance(b, (list, dict)):
        return json.dumps(a, sort_keys=True) == json.dumps(b, sort_keys=True)
    return False


def main():
    env = arriving.settle(HOME)
    with open(f"{HOME}/key", "w") as f:
        f.write(os.environ["BLOODQL_CONVEX_KEY"])
    os.chmod(f"{HOME}/key", 0o600)
    with open(f"{HOME}/config/connections.toml", "a") as f:
        f.write(
            f'[[connection]]\nid = "convex"\nname = "convex"\nengine = "convex"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\nhost = "{os.environ["BLOODQL_CONVEX"]}"\npassword_from = "cat {HOME}/key"\n'
        )
        for name in ("project", "shop"):
            f.write(
                f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "sqlite"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\nfile = "{HOME}/{name}.db"\n'
            )
    open(f"{HOME}/lab.db", "w").close()
    person = arriving.Person(f"{HOME}/config")

    def drop(table):
        if table in S.tables():
            S.drop([table])

    tables = ("customers", "orders", "loose", "everything")
    was = {t: {d["_id"]: d for d in allof(S, t)} for t in tables}
    drop("bql_made")

    def out(kind):
        """Everything into one database. Each has a program of its own."""
        agent, said = files.Agent(env), []
        for t in tables:
            tell(kind, f"drop table if exists {MADE}_{t}")
            good, text = agent.tool("copy_table", connection="convex", table=t, to=kind, into=f"{MADE}_{t}", reason="check", skip_bad_rows="yes")
            said.append((t, good, text))
        return kind, said

    left = {}
    with ThreadPoolExecutor(3) as pool:
        for kind, said in pool.map(out, KINDS):
            for t, good, text in said:
                many = int(tell(kind, f"select count(*) from {MADE}_{t}") or 0) if good else -1
                left[kind, t] = len(was[t]) - many
                # Only what the other database has no way to keep may stay behind, and somebody says so.
                fine = good and (many == len(was[t]) or t == "everything" and many > 35 and "did not fit" in text)
                ok(f"{t} goes from Convex into {kind}, {many} of {len(was[t])}", fine, text)
                if left[kind, t] and fine:
                    print("    " + text.replace("\n", "\n    "))
            time = {"postgres": "to_char({} at time zone 'utc', 'YYYY-MM-DD HH24:MI:SS.US')", "sqlserver": "convert(varchar(26), {}, 121)"}.get(
                kind, "{}"
            ).format('"_creationTime"' if kind in ("postgres", "sqlserver") else "_creationTime")
            first = min(was["orders"].values(), key=lambda d: d["_creationTime"])
            seen = tell(kind, f"select {time} from {MADE}_orders where _id = '{first['_id']}'").split("\n")[-1].strip()
            want = (datetime.datetime(1970, 1, 1) + datetime.timedelta(microseconds=round(first["_creationTime"] * 1000))).isoformat(" ")
            ok(f"the time of a document is a date in {kind}", seen[:23] == want[:23] or seen.rstrip("0") == want.rstrip("0"), (seen, want))

    agent = files.Agent(env)
    for kind in KINDS:
        for t in tables:
            drop("bql_made")
            # ClickHouse keeps bytes as text, so somebody has to say which they are.
            only = ("what", "raw", "whole", "real") if (kind, t) == ("clickhouse", "everything") else ()
            more = (
                {"columns": "\n".join([*(f"{c} = {c}{' bytes' if c == 'raw' else ''}" for c in only), "_id = id", "_creationTime = creationTime"])}
                if only
                else {}
            )
            good, text = agent.tool("copy_table", connection=kind, table=f"{MADE}_{t}", to="convex", into="bql_made", reason="check", **more)
            if not good:
                ok(f"{t} comes back from {kind}", False, text)
                continue
            now = {d["id"]: d for d in allof(S, "bql_made")}
            wrong = []
            for i, d in now.items():
                time = d["creationTime"]
                d = {k: v for k, v in d.items() if k[0] != "_" and k not in ("id", "creationTime")}
                w = {k: v for k, v in was[t][i].items() if k[0] != "_"}
                if t == "loose" and kind in ("mysql", "sqlite", "sqlserver"):
                    # These do not tell Name from name.
                    w["name_2"] = w.pop("name")
                for k in only or {*w, *d}:
                    if not same(w.get(k), d.get(k), kind):
                        wrong.append((k, w.get(k), d.get(k)))
                # Every database keeps millionths of a second.
                if abs(time - was[t][i]["_creationTime"]) > 0.0011:
                    wrong.append(("creationTime", was[t][i]["_creationTime"], time))
            ok(f"{t} comes back from {kind} as it was, {len(now)} documents", not wrong and len(now) == len(was[t]) - left[kind, t], (len(wrong), wrong[:6]))
    drop("bql_made")
    for t in tables:
        drop("bql_made")
        good, text = agent.tool("copy_table", connection="convex", table=t, to="convex", into="bql_made", reason="check")
        key = lambda all: sorted(json.dumps({k: v for k, v in d.items() if k[0] != "_"}, sort_keys=True) for d in all)
        a, b = key(was[t].values()), key(allof(S, "bql_made")) if good else []
        ok(f"{t} goes into another table of Convex without a change", good and a == b, text if not good else [x for x in zip(a, b) if x[0] != x[1]][:2])
    drop("bql_made")

    # A whole project with its links and indexes, and a small shop of another kind on its way in.
    tell("postgres", "drop schema if exists bql_project cascade; create schema bql_project")
    tell("mysql", "drop database if exists bql_project; create database bql_project")
    open(f"{HOME}/project.db", "w").close()
    LINKS = {
        "postgres": "select count(*) from pg_constraint where contype = 'f' and connamespace = 'bql_project'::regnamespace",
        "mysql": "select count(*) from information_schema.referential_constraints where constraint_schema = 'bql_project'",
        "project": "select count(*) from sqlite_schema m join pragma_foreign_key_list(m.name) f where m.type = 'table'",
    }
    INDEXES = {
        "postgres": "select string_agg(indexname, ',' order by indexname) from pg_indexes where schemaname = 'bql_project'",
        "mysql": "select group_concat(distinct index_name) from information_schema.statistics where table_schema = 'bql_project'",
        "project": "select group_concat(name) from sqlite_schema where type = 'index'",
    }
    ask = lambda k, sql: sqlite3.connect(f"{HOME}/project.db").execute(sql).fetchone()[0] if k == "project" else tell(k, sql)
    for k in LINKS:
        more = {} if k == "project" else {"into_schema": "bql_project"}
        good, text = agent.tool("copy_tables", connection="convex", tables="orders, customers, products, events", to=k, reason="check", **more)
        found = [ask(k, one[k]) for one in (LINKS, INDEXES)]
        ok(
            f"four tables go into {k} with their links and indexes",
            good and int(found[0]) >= 2 and "by_city" in str(found[1]) and "could not" not in text,
            (text, found),
        )
    # A table whose rows do not fit stays out, and the others come with their indexes.
    lite = sqlite3.connect(f"{HOME}/project.db")
    lite.executescript("".join(f'drop table "{name}";' for (name,) in lite.execute("select name from sqlite_schema where type = 'table'").fetchall()))
    lite.close()
    good, text = agent.tool("copy_tables", connection="convex", tables="everything, customers, loose", to="project", reason="check")
    there = {name for (name,) in sqlite3.connect(f"{HOME}/project.db").execute("select name from sqlite_schema")}
    ok(
        "a table with a row that does not fit is skipped, and the others go",
        good and "everything did not go in" in text and "NaN" in text and {"customers", "loose", "by_city"} <= there and "everything" not in there,
        (text, there),
    )
    lite = sqlite3.connect(f"{HOME}/shop.db")
    lite.executescript("""
create table bql_shops (id integer primary key, name text not null, opened date);
create table bql_sales (id integer primary key, shop integer not null references bql_shops(id), total numeric(10, 2), at datetime, about json, "Order No." text);
create index by_shop on bql_sales (shop);
with recursive c(i) as (select 1 union all select i + 1 from c where i < 30) insert into bql_shops select i, 'Shop ' || i, date('2020-01-01', '+' || i || ' day') from c;
with recursive c(i) as (select 1 union all select i + 1 from c where i < 9000) insert into bql_sales select i, i % 30 + 1, i / 4.0, datetime('2026-01-01', '+' || i || ' minute'), json_object('n', i), '00' || i from c;
""")
    lite.commit()
    lite.close()
    drop("bql_shops")
    drop("bql_sales")
    good, text = agent.tool("copy_tables", connection="shop", to="convex", reason="check")
    sales = {d["id"]: d for d in allof(S, "bql_sales")} if good else {}
    want = {"id": 7.0, "shop": 8.0, "total": 1.75, "at": 1767226020000.0, "about": {"n": 7.0}, "Order No.": "007"}
    ok(
        "a shop of SQLite goes into Convex",
        len(sales) == 9000 and {k: v for k, v in sales[7.0].items() if k[0] != "_"} == want and "schema.ts" in text,
        (text, sales.get(7.0)),
    )
    # Doing it again must not pour the same rows in twice without a word.
    good, text = agent.tool("copy_tables", connection="shop", to="convex", reason="check")
    asked = str(person.seen[-1])
    ok("doing it again says that the rows are added once more", "added to the ones in it" in asked if good else "already" in text, (good, text, asked))
    drop("bql_shops")
    drop("bql_sales")
    tell("postgres", "drop schema if exists bql_project cascade")
    tell("mysql", "drop database if exists bql_project")
    for kind in KINDS:
        for t in tables:
            tell(kind, f"drop table if exists {MADE}_{t}")
    print(f"{bad} wrong")
    sys.exit(bad > 0)


main()

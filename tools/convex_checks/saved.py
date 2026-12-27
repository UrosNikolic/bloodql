"""Saves tables of Convex to files and brings them back. Every document is the same as before, down to the kind of each value."""

import json, os, re, sys, tempfile
from seed import *
from driver import *

S = server()
d = Db()
bad = 0
folder = tempfile.mkdtemp()
key = lambda x: json.dumps(x, sort_keys=True, ensure_ascii=False)


def ok(what, cond, more=""):
    global bad
    if not cond:
        bad += 1
    print("ok " if cond else "BAD", what, "" if cond else str(more)[:900])


def there(table):
    return sorted(({k: v for k, v in x.items() if k[0] != "_"} for x in allof(S, table)), key=key)


def differ(was, now):
    a, b = [x for x in was if x not in now], [x for x in now if x not in was]
    return (len(was), len(now), key(a[0]) if a else "", key(b[0]) if b else "")


def gone(table):
    a = d.run("drop table if exists " + table, flags=0)
    assert not a.error, a.error


def fields(table):
    """The name in SQL, the real one, and int64 where it holds nothing else, since a file has plain digits then."""
    real = {k for x in allof(S, table) for k in x}
    known = [r for r in d.run(f"select name, type from pragma_table_info('{table}')").rows if r[0][0] != "_"]
    return [
        (n, n if n in real else n.rsplit("_", 1)[0], "int64" if t.split(" |")[0] == "int64" and t.count("|") == t.count("| null") else "as it is")
        for n, t in known
    ]


FORMS = {"jsonl": 3, "json": 2, "sql": 5}
for table in ("loose", "everything", "customers"):
    was = there(table)
    # A look at all of it finds the fields that few documents have.
    d.run(f"select * from {table}")
    names = fields(table)
    # Everything that can stand in a document, also in one column.
    for shown in (False, True):
        for form in FORMS:
            path = os.path.join(folder, f"{table}{shown}.{form}")
            a = d.save(f"select {', '.join(json.dumps(n) for n, _, _ in names)} from {table}", path, FORMS[form], "bql_made", shown)
            if a.error:
                ok(f"{table} is saved as {form}", False, a.error)
                continue
            gone("bql_made")
            if form == "sql":
                assert not d.run("create table bql_made", flags=0).error
                a = d.run(open(path, encoding="utf-8").read(), flags=0)
            else:
                a = d.bring(path, "bql_made", [(i, n, kind) for i, (_, n, kind) in enumerate(names)], [n for _, n, _ in names], new=True)
            now = there("bql_made")
            how = "from the window" if shown else "straight from the database"
            if form == "sql":
                # SQL has one name for `Name` and `name`, so there the second one keeps the name that SQL gave it.
                now = sorted(
                    ({n if k == a else k: v for k, v in x.items() for a, n in [next(((a, n) for a, n, _ in names if a == k), (k, k))]} for x in now), key=key
                )
            before = was
            if table == "everything":
                # Inside of a list or an object whose schema has nothing but int64 there, a file has plain digits as well.
                before, now = (
                    [
                        json.loads(
                            re.sub(
                                r'\{"\$integer": "([^"]+)"\}',
                                lambda m: str(float(int.from_bytes(__import__("base64").b64decode(m[1]), "little", signed=True))),
                                key(x),
                            )
                        )
                        for x in rows
                    ]
                    for rows in (was, now)
                )
            ok(f"{table} comes back the same from {form}, {how}", not a.error and now == before, a.error or differ(before, now))

# A field that nobody had yet, in SQL.
gone("bql_made")
assert not d.run("create table bql_made", flags=0).error
a = d.run("insert into bql_made (name, big) values ('Ann', 5)")
ok("asked in read mode, it only says that it would change something", a.code == "8", (a.code, a.error))
ok("and no column stays behind", "big" not in [r[0] for r in d.run("select name from pragma_table_info('bql_made')").rows])
a = d.run("insert into bql_made (name, big) values ('Ann', 5)", flags=0)
ok("a new field comes with an insert", not a.error and there("bql_made") == [{"name": "Ann", "big": 5.0}], a.error or there("bql_made"))
a = d.run("update bql_made set \"two words\" = 'x, y', big = 6 where name = 'Ann'", flags=0)
ok("and with an update", not a.error and there("bql_made") == [{"name": "Ann", "big": 6.0, "two words": "x, y"}], a.error or there("bql_made"))
a = d.run("update bql_made set big = 7 where nmae = 'Ann'", flags=0)
ok("but not with a condition", bool(a.error) and "nmae" in a.error and there("bql_made")[0]["big"] == 6.0, a.error)
a = d.run([("insert into bql_made (name) values ('Bo')", (), -1), ("insert into bql_made (late) values (json('[1]'))", (), -1)], flags=WHOLE)
ok("together with others each goes in once", not a.error and len(there("bql_made")) == 3 and {"late": [1.0]} in there("bql_made"), a.error or there("bql_made"))
a = d.run("insert into bql_made (exact) values (9007199254740993)", flags=0)
ok("a number that would be rounded is refused", bool(a.error) and "int64(9007199254740993)" in a.error, a.error)
a = d.run("insert into bql_made (exact) values (int64(9007199254740993)), (5), (json('\"5\"')), ('007'), (int64(7))", flags=0)
ok(
    "int64() keeps it",
    not a.error
    and [r[0] for r in d.run("select shown(exact) from bql_made where exact is not null order by _creationTime").rows]
    == ["9007199254740993n", "5", '"5"', '"007"', "7n"],
    a.error or d.run("select shown(exact) from bql_made where exact is not null").rows,
)
a = d.run("insert into bql_made (_mine) values (1)", flags=0)
ok("names with _ are refused", bool(a.error) and "for itself" in a.error, a.error)
a = d.run("insert into customers (nickname) values ('x')", flags=0)
ok("and so is what a schema does not have", bool(a.error) and "convex/schema.ts" in a.error, a.error)

# A field that only one document far inside has.
gone("bql_made")
path = os.path.join(folder, "many.jsonl")
with open(path, "w") as f:
    for i in range(9000):
        f.write(json.dumps({"n": i, **({"rare": "5"} if i == 4500 else {"rare": 5} if i == 4600 else {})}) + "\n")
a = d.bring(path, "bql_made", [(0, "n", "as it is"), (1, "rare", "as it is")], ["n", "rare"], new=True)
assert not a.error, a.error
d.close()
d = Db()
for sql in ("select * from bql_made", "select n, rare from bql_made", 'select "n" from bql_made'):
    a = d.save(sql, os.path.join(folder, "rare.jsonl"), 3)
    rows = [json.loads(x) for x in open(os.path.join(folder, "rare.jsonl")).read().splitlines()]
    had = sorted((x["rare"] for x in rows if "rare" in x), key=str)
    ok(
        f"{sql} has the fields that few documents have",
        not a.error and len(rows) == 9000 and (had == ["5", 5] or "rare" not in sql and "*" not in sql),
        a.error or (len(rows), had),
    )
    os.unlink(os.path.join(folder, "rare.jsonl"))

# What was worked out in SQL has no field, and is written like everywhere else.
a = d.save("select count(*) as n, max(points) as points, max(name) as name from customers", os.path.join(folder, "count.json"), 2)
had = json.load(open(os.path.join(folder, "count.json")))
ok("numbers that SQL worked out stay numbers", not a.error and had[0]["n"] == 400 and isinstance(had[0]["points"], (int, float)), a.error or had)

# The other kinds of files say as much as they can.
for form, ending in ((0, "csv"), (4, "md"), (6, "xlsx"), (7, "parquet")):
    for table in ("everything", "loose", "customers"):
        path = os.path.join(folder, f"{table}.{ending}")
        a = d.save(f"select * from {table}", path, form, table)
        ok(f"{table} is saved as {ending}", not a.error and os.path.getsize(path) > 100, a.error)
gone("bql_made")
d.close()
sys.exit(1 if bad else 0)

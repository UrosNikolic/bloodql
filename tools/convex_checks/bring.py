"""Files of rows into Convex, with every kind of value, into tables with a schema and without one."""

import json, os, sys, tempfile, threading, time
from seed import *
from driver import *

S = server()
d = Db()
bad = 0
folder = tempfile.mkdtemp()


def ok(what, cond, more=""):
    global bad
    if not cond:
        bad += 1
    print("ok " if cond else "BAD", what, "" if cond else more)


def file(name, text):
    path = os.path.join(folder, name)
    with open(path, "wb") as f:
        f.write(text if isinstance(text, bytes) else text.encode())
    return path


def lines(name, rows):
    return file(name, "".join(json.dumps(r, ensure_ascii=False) + "\n" for r in rows))


def there(table):
    # Oldest first, and without what Convex adds.
    return [{k: v for k, v in x.items() if k[0] != "_"} for x in sorted(allof(S, table), key=lambda x: x["_creationTime"])]


def gone(table):
    d.run("drop table if exists " + table, flags=0)


def why(a):
    return a.error or "it said nothing"


gone("bql_made")

# A CSV into a new table.
path = file(
    "a.csv",
    'name,age,big,ok,note,tags,day,at,_id\nAnn,41,9007199254740993,yes,"a ""quoted"" word","[1,2]",2024-02-29,2024-02-29T12:00:00.5Z,x\nZoë,,5,false,,,,,y\n李雷,-3.5e2,-1,TRUE,"two\nlines","{""a"":1}",1969-12-31,1969-12-31 23:59:59+00:00,z\n',
)
cols = [
    (0, "name", "string"),
    (1, "age", "number"),
    (2, "big", "int64"),
    (3, "ok", "boolean"),
    (4, "note", "string"),
    (5, "tags", "any"),
    (6, "day", "string"),
    (7, "at", "number"),
]
a = d.bring(path, "bql_made", cols, new=True)
ok("a CSV makes a table", not a.error and a.affected == 3, why(a))
want = [
    {"name": "Ann", "age": 41.0, "ok": True, "note": 'a "quoted" word', "tags": [1.0, 2.0], "day": "2024-02-29", "at": 1709208000500.0},
    {"name": "Zoë", "ok": False},
    {"name": "李雷", "age": -350.0, "ok": True, "note": "two\nlines", "tags": {"a": 1.0}, "day": "1969-12-31", "at": -1000.0},
]
had = there("bql_made")
for x in had:
    x.pop("big", None)
had = sorted(had, key=lambda x: x["name"])
ok("every value of it is right, and empty places are no fields", had == sorted(want, key=lambda x: x["name"]), had)
a = d.run("select name, shown(big), typeof(big) from bql_made order by name")
ok("whole numbers keep every digit", [r[1] for r in a.rows] == ["9007199254740993", "5", "-1"] and {r[2] for r in a.rows} == {"integer"}, a.rows or why(a))
a = d.bring(path, "bql_made", cols, new=True)
ok("a table that is there is not made again", bool(a.error) and "already" in a.error and len(there("bql_made")) == 3, why(a))

# JSON keeps what it is.
rows = [
    {"name": "5", "v": 5, "deep": {"x": None, "y": [1, "1", True]}, "code": "007"},
    {"name": "null", "v": None, "code": 7},
    {"v": "true", "n": {"$integer": "AQAAAAAAAAA="}, "b": {"$bytes": "AP8="}, "e": "\u0000\U0001f680"},
    {"v": 1e21, "name": ""},
]
names = ["name", "v", "deep", "code", "n", "b", "e"]
gone("bql_made")
a = d.bring(lines("b.jsonl", rows), "bql_made", [(i, n, "as it is") for i, n in enumerate(names)], names, new=True)
ok("JSON lines make a table", not a.error and a.affected == 4, why(a))
key = lambda x: json.dumps(x, sort_keys=True)
ok("nothing of them changes its kind", sorted(there("bql_made"), key=key) == sorted(rows, key=key), there("bql_made"))
gone("bql_made")
a = d.bring(file("c.json", json.dumps(rows)), "bql_made", [(i, n, "as it is") for i, n in enumerate(names)], names, new=True)
ok("so does a JSON list", not a.error and sorted(there("bql_made"), key=key) == sorted(rows, key=key), why(a))

# A table that is there and has no schema takes any new field.
a = d.bring(file("d.csv", "extra\n007\n12\ntrue\n"), "bql_made", [(0, "extra", "any")])
ok(
    "a new field goes into a table without a schema, and 007 stays a code",
    not a.error and [x["extra"] for x in there("bql_made") if "extra" in x and x["extra"] in ("007", 12.0, True)].__len__() == 3,
    why(a),
)

# What does not fit is found before anything is sent.
n = len(there("bql_made"))
a = d.bring(file("e.csv", "a\n1\n2\nx\n12345678901234567890\n"), "bql_made", [(0, "a", "number")])
ok(
    "one wrong value keeps all of them out",
    bool(a.error) and a.code == "rows" and len(there("bql_made")) == n and [r[0] for r in a.rows] == ["4", "5"],
    (why(a), a.rows),
)
ok("and says why", "not a number" in a.rows[0][3] and "round" in a.rows[1][3], a.rows)
a = d.bring(file("e.csv", "a\n1\n2\nx\n"), "bql_made", [(0, "a", "number")], skip=True)
ok("or only the wrong one", not a.error and a.affected == 2 and len(there("bql_made")) == n + 2 and len(a.rows) == 1, why(a))
gone("bql_made")
a = d.bring(file("e.csv", "a\n1\nx\n"), "bql_made", [(0, "a", "number")], new=True)
ok("a new table is not left behind", bool(a.error) and not d.run("select name from _convex_tables where name = 'bql_made'").rows, why(a))

# The schema of the project.
d.run("delete from everything where what like 'brought%'", flags=0)
rows = [
    {
        "what": "brought 1",
        "nothing": None,
        "whole": 5,
        "real": 2,
        "yes": True,
        "text": "t",
        "raw": {"$bytes": "AP8="},
        "list": [1, "a"],
        "object": {"a": 1, "b": [1, 2]},
        "record": {"k": 1},
        "any": {"z": None},
        "whole_literal": 7,
        "either": "5",
    },
    {"what": "brought 2", "either": 5},
]
names = list(rows[0])
a = d.bring(lines("f.jsonl", rows), "everything", [(i, n, "") for i, n in enumerate(names)], names)
ok("every type of the schema takes its values", not a.error and a.affected == 2, (why(a), a.rows))
a = d.run(
    "select whole, real, yes, text, shown(raw), list, object, record, shown(any), whole_literal, shown(either), typeof(whole) from everything where what = 'brought 1'"
)
ok(
    "and they come back the same",
    a.rows and a.rows[0][:5] == ["5", "2", "true", "t", "x'00ff'"] and a.rows[0][10] == '"5"' and a.rows[0][11] == "integer",
    a.rows or why(a),
)
n = len(there("everything"))
for what, row, says in (
    ("a literal", {"what": "brought 3", "whole_literal": 8}, "literal"),
    ("a list of the wrong kind", {"what": "brought 3", "object": {"a": 1, "b": ["x"]}}, "allows"),
    ("a field that is too many inside", {"what": "brought 3", "object": {"a": 1, "b": [], "c": 1}}, "allows"),
    ("a field that is missing inside", {"what": "brought 3", "object": {"b": []}}, "allows"),
    ("a null where none may be", {"what": None}, "wants a value"),
    ("a value that is missing", {"text": "x"}, "wants a value"),
    ("a kind that none of them is", {"what": "brought 3", "either": True}, "This is not"),
):
    a = d.bring(lines("g.jsonl", [{"what": "brought 4"}, row]), "everything", [(i, n, "") for i, n in enumerate(names)], names)
    ok(
        "the schema refuses " + what,
        bool(a.error) and a.code == "rows" and a.rows and says in a.rows[0][3] and a.rows[0][0] == "2" and len(there("everything")) == n,
        (why(a), a.rows),
    )
a = d.bring(file("h.csv", "what,more\nbrought 5,x\n"), "everything", [(0, "what", ""), (1, "more", "string")])
ok("a field that the schema does not have is said by its name", bool(a.error) and '"more"' in a.error and "schema.ts" in a.error, why(a))
a = d.bring(file("i.csv", "_id\nx\n"), "everything", [(0, "_id", "string")])
ok("nobody chooses an id", bool(a.error) and "_id" in a.error, why(a))
a = d.bring(file("i.csv", "link,what\nnot an id,brought 6\n"), "everything", [(0, "link", ""), (1, "what", "")])
ok("only Convex knows that an id is none, and says so", bool(a.error) and len(there("everything")) == n, why(a))
d.run("delete from everything where what like 'brought%'", flags=0)
a = d.bring(file("i.csv", "a\nx\n"), "_storage", [(0, "a", "string")])
ok("its own tables stay as they are", bool(a.error) and "itself" in a.error, why(a))

# Many of them, a stop on the way, and what is there afterwards.
gone("bql_made")
many = 20000 if WHERE == "cloud" else 60000
path = file("many.csv", "n,name,city,score\n" + "".join(f"{i},Person {i},City {i % 97},{i / 7}\n" for i in range(many)))
cols = [(0, "n", "number"), (1, "name", "string"), (2, "city", "string"), (3, "score", "number")]
t = time.time()
a = d.bring(path, "bql_made", cols, new=True, most=120)
t = time.time() - t
a2 = d.run("select count(*), count(distinct n), sum(n) from bql_made")
ok(
    f"{many} rows arrive once each, {many / t:.0f} a second",
    not a.error and a.affected == many and a2.rows and a2.rows[0][0] == str(many) and a2.rows[0][1] == str(many),
    (why(a), a2.rows, a2.error),
)
gone("bql_made")
left, early = [], 0
for after in (0.005, 0.02, 0.04, 0.06, 0.09, 0.13, 0.18, 0.25, 0.4):
    threading.Timer(after * (1 if WHERE == "local" else 4), lambda: L.bql_cancel(d.id, d.n)).start()
    a = d.bring(path, "bql_made", cols, new=True, most=120)
    early += a.status == 2
    time.sleep(0.3)
    left += [(after, a.status, why(a)) for _ in d.run("select name from _convex_tables where name = 'bql_made'").rows]
    gone("bql_made")
# While the connection of an import is still being made, up to its very end.
few = file("few.csv", "n,name,city,score\n1,a,b,2\n")
one = Db()
t = time.time()
one.run("select 1")
t = time.time() - t
one.close()
for i in range(60 if WHERE == "local" else 25):
    one = Db()
    threading.Timer(t * (0.5 + i % 25 / 30), lambda x=one: L.bql_cancel(x.id, x.n)).start()
    one.bring(few, "bql_made", cols, new=True, most=60)
    one.close()
gone("bql_made")
ok("stopped at any moment, the new table is gone", early > 4 and not left, (early, left))
gone("bql_made")
d.close()
print("bad", bad)
sys.exit(1 if bad else 0)

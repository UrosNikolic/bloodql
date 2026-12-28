"""Documents that go into an empty table with their own ids and times, all of them or none."""

import json, os, sys, tempfile, threading, time
from seed import *
from driver import *

S = server()
d = Db()
bad = 0
folder = tempfile.mkdtemp()
MADE = ("bql_made", "bql_shops", "bql_sales")


def ok(what, cond, more=""):
    global bad
    if not cond:
        bad += 1
    print("ok " if cond else "BAD", what, "" if cond else more, flush=True)


def lines(name, rows):
    path = os.path.join(folder, name)
    with open(path, "w") as f:
        f.writelines(json.dumps(r, ensure_ascii=False) + "\n" for r in rows)
    return path


def drop():
    for t in MADE:
        d.run("drop table if exists " + t, flags=0)


def docs(table):
    return sorted(json.dumps(x, sort_keys=True) for x in allof(S, table)) if table in S.tables() else None


def number(table):
    return next((k for k, v in S.system("frontend/getTableMapping", {"componentId": None}).items() if v == table), None)


def fields(rows, only=None):
    names = []
    for r in rows:
        names += [k for k in r if k not in names]
    kinds = {"_id": "string", "_creationTime": "number"}
    return names, [(i, n, kinds.get(n, "any")) for i, n in enumerate(names) if not only or n in only]


drop()
# Every kind of value that there is, and more documents than one part of an upload holds.
many = 30000 if WHERE == "local" else 6000
all_kinds = [{k: v for k, v in x.items() if k[0] != "_"} for x in allof(S, "everything")]
# A number without a part behind the dot stays a number, also deep inside, and what looks like one in a text is a text.
all_kinds.append({"n": 5.0, "deep": {"a": [1.0, whole(1), -7.0, {"b": 0.0, "q": 'one "3\\" 4, 5 "'}]}, "text 6": "7, 8"})
S.add("bql_made", all_kinds)
for k in range(0, many, 4000):
    S.add("bql_made", [{"n": float(i), "name": f"Zoë {i}", "noise": os.urandom(150).hex(), "big": whole(i * 2**40)} for i in range(k, min(many, k + 4000))])
rows = allof(S, "bql_made")
want = docs("bql_made")
names, cols = fields(rows)
path = lines("made.jsonl", rows)
drop()
t = time.time()
a = d.bring(path, "bql_made", cols, names, new=True, form=3)
ok(
    f"{len(rows):,} documents come back as they were, ids and times included ({time.time() - t:.1f} s)",
    not a.error and a.affected == len(rows) and docs("bql_made") == want,
    (a.error, a.affected),
)
a = d.run("select count(*), count(distinct _id) from bql_made")
ok("and the table can be read right away", a.rows == [[str(len(rows))] * 2], a.error or a.rows)
one = rows[len(rows) // 2]
a = d.run("select _id from bql_made where _id = '%s'" % one["_id"])
ok("and a document is found by its id", a.rows == [[one["_id"]]], a.error or a.rows)

# A table that has documents gets no ids of others.
a = d.bring(path, "bql_made", cols, names, form=3)
ok("a table with documents says no", a.error and "documents already" in a.error and "Leave out _id" in a.error, a.error)
ok("and keeps what it has", docs("bql_made") == want)

# Another table has taken the number of these ids. An empty one makes room, and one with documents does not.
some = rows[:50]
few = lines("few.jsonl", some)
drop()
# Bringing them there and taking them out again leaves an empty table that has the number.
a = d.bring(few, "bql_shops", cols, names, new=True, form=3)
d.run("delete from bql_shops", flags=0)
before = number("bql_shops")
ok("a table is empty and has their number", not a.error and allof(S, "bql_shops") == [], a.error)
a = d.bring(few, "bql_made", cols, names, new=True, form=3)
ok(
    "an empty table with the same number makes room",
    not a.error and docs("bql_made") == sorted(json.dumps(x, sort_keys=True) for x in some) and "bql_shops" in S.tables(),
    a.error,
)
ok("and it was the same number", number("bql_made") == before != number("bql_shops"), (before, number("bql_made"), number("bql_shops")))
drop()
S.add("bql_shops", [{"name": "Oslo"}])
S_id = S.page("bql_shops", 5)["page"][0]["_id"]
clash = lines("clash.jsonl", [{"_id": S_id, "name": "Bergen"}])
a = d.bring(clash, "bql_made", [(0, "_id", "string"), (1, "name", "string")], ["_id", "name"], new=True, form=3)
ok("one that has documents does not, and is named", a.code == "rows" and "bql_shops" in str(a.rows) and "bql_made" not in S.tables(), (a.error, a.code, a.rows))
ok("and nothing happens to it", len(allof(S, "bql_shops")) == 1)
drop()

# What is no id, or the id of another table, is a row that does not fit.
other = allof(S, "customers")[0]["_id"]
wrong = [some[0], {**some[1], "_id": "hello"}, {**some[2], "_id": other}, some[3], {"name": "new"}]
names2, cols2 = fields(wrong)
p = lines("wrong.jsonl", wrong)
a = d.bring(p, "bql_made", cols2, names2, new=True, form=3)
ok(
    "wrong ids are found before anything is sent",
    a.code == "rows" and "no id of Convex" in str(a.rows) and "another table" in str(a.rows) and "bql_made" not in S.tables(),
    (a.error, a.rows),
)
a = d.bring(p, "bql_made", cols2, names2, new=True, skip=True, form=3)
had = allof(S, "bql_made") if "bql_made" in S.tables() else []
ok(
    "and left out when that is wanted, and one without an id gets one",
    not a.error and a.affected == 3 and {x["_id"] for x in had} >= {some[0]["_id"], some[3]["_id"]} and len(had) == 3,
    (a.error, a.affected, len(had)),
)
drop()

# The same id twice.
a = d.bring(lines("twice.jsonl", [some[0], some[1], some[0]]), "bql_made", cols, names, new=True, form=3)
ok("the same id twice is told, and leaves nothing", a.error and "same _id" in a.error and "bql_made" not in S.tables(), (a.error, a.affected))
drop()

# Only the times.
a = d.bring(
    lines("times.jsonl", [{"_creationTime": 1.7e12, "name": "old"}]),
    "bql_made",
    [(0, "_creationTime", "number"), (1, "name", "string")],
    ["_creationTime", "name"],
    new=True,
    form=3,
)
had = allof(S, "bql_made") if "bql_made" in S.tables() else []
ok("the time alone can come along as well", not a.error and [x["_creationTime"] for x in had] == [1.7e12], (a.error, had))
drop()

# Stopped at any moment, it is all there or not at all.
usual = None
seen = {"all": 0, "none": 0}
for i in range(14 if WHERE == "local" else 8):
    L_ticket = d.n + 1
    if usual:
        timer = threading.Timer(usual * i / (12 if WHERE == "local" else 7), L.bql_cancel, (d.id, L_ticket))
        timer.start()
    t = time.time()
    a = d.bring(path, "bql_made", cols, names, new=True, form=3)
    if usual:
        timer.join()
    usual = usual or time.time() - t
    now = len(allof(S, "bql_made")) if "bql_made" in S.tables() else None
    fine = now == len(rows) and not a.error if a.status == 0 else now is None and a.status == 2
    seen["all" if a.status == 0 else "none"] += 1
    if not fine:
        ok(f"stopped after {usual * i / 12:.2f} s", False, (a.status, a.error, now))
    drop()
ok(f"stopped at {sum(seen.values())} moments it was all there or not at all ({seen['none']} times nothing)", seen["none"] > 2)
drop()
d.close()
print(bad, "wrong")
sys.exit(1 if bad else 0)

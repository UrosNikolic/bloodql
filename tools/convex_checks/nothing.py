"""Missing and null, in statements exactly as the app sends them."""

import sys
from seed import *
from driver import *

S = server()
d = Db()
bad = 0
run = d.run


def w(sql, p=(), **k):
    return run(sql, p, flags=0, **k)


d.run = w


def ok(what, cond, more=""):
    global bad
    if not cond:
        bad += 1
    print("ok " if cond else "BAD", what, "" if cond else more)


d.run("delete from everything where what = 'nothing'")
a = d.run("insert into everything(what) values ('nothing')")
assert not a.error, a.error


def now():
    return next(x for x in allof(S, "everything") if x["what"] == "nothing")


i = now()["_id"]


def put(col, mark, val, old, oldval):
    p = [*val, i, *oldval]
    return d.run(f'update "everything" set "{col}" = {mark} where "_id" = ? and shown("{col}") is {old}', p, expected=1)


a = put("any", "?", [None], "unset()", [])
ok("a missing field becomes null", not a.error and now().get("any", "gone") is None, (a.error, now()))
a = put("any", "unset()", [], "unset()", [])
ok("null is not taken for missing", bool(a.error), now())
a = put("any", "unset()", [], "?", [None])
ok("null becomes missing", not a.error and "any" not in now(), (a.error, now()))
a = put("any", "?", ["5"], "?", [None])
ok("missing is not taken for null", bool(a.error), now())
a = put("text", "?", [None], "unset()", [])
ok("a field that takes no null is left out", not a.error and "text" not in now(), (a.error, now()))
# What the review shows, run by hand, gives what was on screen.
for lit, want in (
    ("5.0", 5.0),
    ('json(\'{"$integer":"5"}\')', whole(5)),
    ("'\"5\"'", "5"),
    ("'true'", True),
    ("'[1]'", [1.0]),
    ("x'00ff'", raw(b"\0\xff")),
    ("'abc'", "abc"),
    ("'2.5n'", "2.5n"),
    ("5.0", 5.0),
    ("-0.0", real(-0.0)),
    ("null", None),
):
    a = d.run(f"update everything set any = {lit} where _id = '{i}'")
    x = now().get("any", "gone")
    ok(f"written {lit}", json.dumps(x) == json.dumps(want), (a.error, x))
r = d.run("select name, optional, empty, nulls from _convex_fields where tbl in ('everything','customers','loose')").rows
print(r[:12])
d.run("delete from everything where what = 'nothing'")
print("bad", bad)

d.close()
sys.exit(1 if bad else 0)

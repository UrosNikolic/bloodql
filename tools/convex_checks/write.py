"""Changes through the engine, and what Convex has afterwards."""

import json, sys
from seed import *
from driver import *

S = server()
d = Db()
bad = 0


def ok(what, cond, more=""):
    global bad
    if not cond:
        bad += 1
    print("ok " if cond else "BAD", what, "" if cond else more)


def un(v):
    import base64, struct

    return struct.unpack("<q", base64.b64decode(v["$integer"]))[0]


def w(sql, p=(), **k):
    return d.run(sql, p, flags=k.pop("flags", 0), **k)


def doc(t, **k):
    return next((x for x in allof(S, t) if all(x.get(a) == b for a, b in k.items())), None)


a = w(
    "insert into customers (name, email, vip, points, city, address) values ('New Ann', 'new@x', 1, 9007199254740993, 'Oslo', '{\"street\":\"A\",\"zip\":\"1\"}')"
)
x = doc("customers", email="new@x")
ok(
    "insert",
    not a.error and a.affected == 1 and x["points"] == whole(2**53 + 1) and x["vip"] is True and x["address"] == {"street": "A", "zip": "1"},
    (a.error, x),
)
i = x["_id"]
a = w("update customers set points = ?, vip = ?, city = null where _id = ?", ("-3", "false", i), expected=1)
x = doc("customers", _id=i)
ok("update from texts", not a.error and x["points"] == whole(-3) and x["vip"] is False and "city" not in x, (a.error, x))
for flags in (0, 2):
    # Everything is sent at once, so the documents have to be counted before that.
    for what, sql in (
        ("more", "update customers set points = 77 where email like 'c1%'"),
        ("none", "update customers set points = 77 where _id = 'nobody'"),
        ("deleted", "delete from customers where email like 'c1%'"),
        ("added", "insert into customers (name, email, vip) values ('x', 'extra@x', 0), ('y', 'extra@y', 0)"),
    ):
        before = sorted(json.dumps(v, sort_keys=True) for v in allof(S, "customers"))
        a = w(sql, expected=1, flags=flags)
        ok(
            f"another number than expected changes nothing, {what}",
            a.code == "conflict" and "nothing was changed" in a.error and before == sorted(json.dumps(v, sort_keys=True) for v in allof(S, "customers")),
            (a.code, a.error),
        )
a = w("update customers set address = unset() where _id = ?", (i,))
x = doc("customers", _id=i)
ok("unset", not a.error and "address" not in x, (a.error, x))
a = w("update customers set name = null where _id = ?", (i,))
ok("a required field stays", a.error and "name" in a.error and doc("customers", _id=i)["name"] == "New Ann", a.error)
print("     ", a.error, "| hint", (a.hint or "")[:120])
a = w("update customers set points = 'many' where _id = ?", (i,))
ok("a wrong kind", a.error, a.error)
print("     ", a.error)
a = w("update customers set _id = 'x' where _id = ?", (i,))
ok("the id stays", a.error, a.error)
print("     ", a.error)
a = w("update customers set name = 'z' where _id = ?", (i,), flags=READ)
ok("reading only", a.error and doc("customers", _id=i)["name"] == "New Ann")
print("     ", a.error)
a = w([("update customers set name = 'one' where _id = ?", (i,), 1), ("update customers set name = 'two' where _id = 'nobody'", (), 1)], flags=WHOLE)
ok("a conflict sends nothing", a.code == "conflict" and doc("customers", _id=i)["name"] == "New Ann", a.error)
print("     ", a.error)
a = w(
    [
        ("update customers set name = 'one' where _id = ?", (i,), 1),
        ("update customers set email = 'nn@x' where _id = ?", (i,), 1),
        ("insert into customers(name,email,vip) values('b','bb@x',0)", (), 1),
    ],
    flags=WHOLE,
)
x = doc("customers", _id=i)
ok("three together", not a.error and x["name"] == "one" and x["email"] == "nn@x" and doc("customers", email="bb@x"), (a.error, x))
a = w([("update customers set name = 'saved' where _id = ?", (i,), 1), ("insert into customers(name,vip) values('no mail',0)", (), 1)], flags=WHOLE)
ok("half saved is told", a.error and a.code == "partly" and doc("customers", _id=i)["name"] == "saved", a.error)
print("     ", a.error)
a = w("delete from customers where email in ('nn@x','bb@x')")
ok("delete", a.affected == 2 and not doc("customers", _id=i), a.error)
a = w("update customers set name = 'trial'", flags=TRIAL)
ok("a trial changes nothing", not a.error and a.affected > 100 and not doc("customers", name="trial"), (a.error, a.affected))
before = S.tables()
names = lambda: sorted(json.dumps(x, sort_keys=True) for x in allof(S, "customers"))
had = names()
for what, many in (
    ("create", [("create table bql_try (x)", (), -1)]),
    ("drop", [("drop table bql_pace", (), -1)]),
    ("commit", [("delete from customers", (), -1), ("commit", (), -1)]),
    ("end", [("delete from customers", (), -1), ("/* x */ END", (), -1)]),
):
    a = w(many, flags=TRIAL)
    ok(f"a trial with {what} sends nothing", a.error and names() == had and S.tables() == before, a.error)
    print("     ", a.error)
for what, many in (
    ("drop", [("update customers set name = name", (), -1), ("drop table bql_pace", (), -1)]),
    ("commit", [("delete from customers", (), -1), ("commit", (), -1)]),
):
    a = w(many, flags=WHOLE)
    ok(f"a group with {what} sends nothing", a.error and names() == had and S.tables() == before, a.error)
    print("     ", a.error)
# While a statement is only looked at, what can never work says so, and the rest asks first.
for sql, code, words in (
    ("drop table customers", None, "convex/schema.ts"),
    ("drop table _storage", None, "keeps this table"),
    ("drop table bql_nowhere", None, "no table"),
    ("create table orders", None, "already"),
    ("create table bql_try", "8", "only reads"),
    ("drop table loose", "8", "only reads"),
):
    a = w(sql, flags=1)
    ok(f"{sql} is told before it runs", (a.code or None) == code and words in (a.error or "") and S.tables() == before, (a.code, a.error))
n = len(allof(S, "orders"))
a = w("update orders set status = 'paid' where status = 'new'")
ok("many with one value", not a.error and a.affected > 10 and not doc("orders", status="new"), (a.error, a.affected))
print("     ", a.affected, "in", round(a.ms), "ms")
a = w("update orders set status = 'lost' where status = 'paid'")
ok("a value outside of the union", a.error, a.error)
print("     ", a.error)
a = w("update orders set note = null where note = 'hi'")
ok("null where null is allowed", not a.error and not doc("orders", note="hi"), a.error)


# Several ids at once, in every way they are written, and each time exactly those documents.
def mine():
    return [x for x in allof(S, "customers") if x.get("email") == "ids@x"]


for how in ("delete", "update"):
    for name, where_, args, want in (
        ("a list of ids", "_id in (?,?,?)", 3, 3),
        ("ids or ids", "_id = ? or _id = ? or _id = ?", 3, 3),
        ("one id", "_id = ?", 1, 1),
        ("one id in a list", "_id in (?)", 1, 1),
        ("the same id twice", "_id in (?,?)", 0, 1),
        ("ids from a query", "_id in (select _id from customers where email = 'ids@x' and points < 3)", -1, 3),
        ("ids and more", "_id in (?,?,?) and points < 2", 3, 2),
    ):
        w("delete from customers where email = 'ids@x'")
        for k in range(6):
            a = w(f"insert into customers(name, email, vip, points) values ('n', 'ids@x', 0, {k})")
            assert not a.error, a.error
        ids = [x["_id"] for x in sorted(mine(), key=lambda x: un(x["points"]))]
        give = [ids[0]] * 2 if args == 0 else ids[: max(args, 0)]
        a = w(f"delete from customers where {where_}" if how == "delete" else f"update customers set name = 'hit' where {where_}", give)
        now = mine()
        hit = 6 - len(now) if how == "delete" else sum(x["name"] == "hit" for x in now)
        ok(f"{how} with {name}", not a.error and hit == want and a.affected == want, (a.error, a.affected, hit, want))
w("delete from customers where email = 'ids@x'")
E = lambda q: doc("everything", what=q)
w("insert into everything(what) values('mine')")
i = E("mine")["_id"]
for col, given, want in (
    ("real", "NaN", real(float("nan"))),
    ("real", "-Infinity", real(float("-inf"))),
    ("real", "1e3", 1000.0),
    ("real", "-0", real(-0.0)),
    ("whole", "-9223372036854775808", whole(-(2**63))),
    ("raw", "x'00ff'", raw(b"\0\xff")),
    ("raw", "0x", raw(b"")),
    ("text", "5", "5"),
    ("text", '"q"', '"q"'),
    ("text", '\U0001f9db\n"', '\U0001f9db\n"'),
    ("either", "5", 5.0),
    ("either", '"5"', "5"),
    ("either", "abc", "abc"),
    ("any", "true", True),
    ("any", '[1,{"$integer":"2"},"x"]', [1.0, whole(2), "x"]),
    ("any", '{"a b":{"":null}}', {"a b": {"": None}}),
    ("object", '{"a":1,"b":[1,2]}', {"a": 1.0, "b": [whole(1), whole(2)]}),
    ("list", "[]", []),
    ("record", '{"x":2}', {"x": 2.0}),
    ("yes", "TRUE", True),
    ("whole_literal", "7", whole(7)),
):
    w(f"update everything set {col} = unset() where _id = ?", (i,))
    a = w(f"update everything set {col} = ? where _id = ?", (given, i))
    x = doc("everything", _id=i).get(col, "nothing")
    ok(f"{col} from {given!r}", json.dumps(x) == json.dumps(want), (a.error, x))
for v in (whole(5), "5", 5.0, True):
    S.system("frontend/patchDocumentsFields", {"table": "everything", "componentId": None, "ids": [i], "fields": {"any": v}}, "mutation")
    g = "6n" if isinstance(v, dict) else "false" if v is True else '"6"' if v == "5" else "6"
    w("update everything set any = ? where _id = ?", (g, i))
    x = doc("everything", _id=i)["any"]
    ok(f"any keeps being {v}", (convexkind := lambda q: "w" if isinstance(q, dict) else type(q).__name__)(x) == convexkind(v), x)
for col, bad_ in (
    ("whole", "1.5"),
    ("whole", "9223372036854775808"),
    ("raw", "zz"),
    ("object", "{a:1}"),
    ("list", "5"),
    ("yes", "maybe"),
    ("real", "five"),
    ("link", "nobody"),
):
    a = w(f"update everything set {col} = ? where _id = ?", (bad_, i))
    ok(f"{col} refuses {bad_}", a.error, x)
    print("     ", a.error)
w("delete from everything where what = 'mine'")
S.drop([t for t in ("bql_made",) if t in S.tables()])
a = w("create table bql_made (x text)")
ok("a table is made", "bql_made" in S.tables(), a.error)
a = w("create table bql_made (x)")
print("     ", a.error)
a = w("insert into bql_made (_id) values (null)")
ok("an empty document", not a.error and len(allof(S, "bql_made")) == 1, a.error)
a = w("drop table bql_made")
ok("and dropped", "bql_made" not in S.tables(), a.error)
a = w("drop table customers")
print("     ", a.error)
a = w("alter table customers add column x")
print("     ", a.error)
a = w("insert into \"counter/counts\" (name, value) values ('b', 7)")
ok(
    "inside of a component",
    any(x["name"] == "b" for x in allof(S, "counts", next(k["id"] for k in S.system("frontend/components:list") if k["path"] == "counter"))),
    a.error,
)
w("delete from \"counter/counts\" where name='b'")
a = w("begin; select 1")
print("     ", a.error)
a = w("begin")
ok("no open transaction", a.error, a.error)
print("     ", a.error)
print("bad", bad)

d.close()
sys.exit(1 if bad else 0)

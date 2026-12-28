"""Ids at any depth of a field are known with the table they point at, and with a join that finds what they stand for."""

import json
from driver import *

d = Db()
bad = 0


def ok(what, good, more=""):
    global bad
    bad += not good
    print("ok " if good else "BAD", what, "" if good else more)


def ids(value, label):
    """The ids that stand where the label says, as in `items[].product`."""
    here = [value]
    for part in label.replace("[]", ".[]").split(".")[1:]:
        found = []
        for one in here:
            if part == "[]" and isinstance(one, list):
                found += one
            elif part == "[]" and isinstance(one, dict):
                found += list(one.values()) + list(one)
            elif isinstance(one, dict) and part in one:
                found.append(one[part])
        here = found
    return {x for x in here if isinstance(x, str)}


people = [r[0] for r in d.run("select _id from customers limit 5").rows]
goods = [r[0] for r in d.run("select _id from products limit 5").rows]
orders = [r[0] for r in d.run("select _id from orders limit 3").rows]
for n in range(3):
    items = [{"product": g, "amount": float(k)} for k, g in enumerate(goods[: n + 1])] + ([{"product": goods[0], "amount": 9.0}] if n == 2 else [])
    values = [orders[n], json.dumps(items), people[n] if n else orders[0], json.dumps({"who": people[n + 1]}), json.dumps({p: True for p in people[: n + 1]})]
    a = d.run('insert into events (kind, "order", amount, items, about, "by", seen) values (\'sale\', ?1, 1, ?2, ?3, ?4, ?5)', values, 0)
    ok(f"event {n} is added", not a.error, a.error)

known = d.run("select tbl, name, points, label, joins from _convex_links order by rowid").rows
want = {
    ("events", "items", "products", "items[].product"),
    ("events", "about", "customers", "about"),
    ("events", "about", "orders", "about"),
    ("events", "by", "customers", "by.who"),
}
want |= {
    ("events", "seen", "customers", "seen[]"),
    ("orders", "products", "products", "products[]"),
    ("orders", "customer", "customers", "customer"),
    ("products", "photo", "_storage", "photo"),
}
got = {tuple(r[:4]) for r in known}
ok("every place of an id is known", want <= got, want - got)
ok("nothing else is", all(r[2] for r in known) and not [r for r in known if r[0] == "loose"], known)

kinds = dict(d.run("select name, word from _convex_fields where tbl = 'events'").rows)
ok("an id of either of two tables is called an id", kinds["about"] == "id" and kinds["items"] == "object[]" and kinds["kind"] == "string", kinds)

for table, name, points, label, joins in known:
    if table not in ("events", "orders") or points == "_storage":
        continue
    on = joins.replace("{from}", f'a."{name}"').replace("{to}", "b._id") if joins else f'a."{name}" = b._id'
    a = d.run(f"select a._id, b._id from {table} a join {points} b on {on}", rows=5000)
    there = {r[0] for r in d.run(f"select _id from {points}").rows}
    mine = set()
    for one, value in d.run(f'select _id, "{name}" from {table}').rows:
        if value is None:
            continue
        inside = json.loads(value) if value[:1] in "[{" else value
        mine |= {(one, x) for x in ids(inside, label) if x in there}
    ok(
        f"{table}.{label} to {points}, {len(mine)} pairs",
        not a.error and mine and len(a.rows) == len(mine) and {tuple(r) for r in a.rows} == mine,
        (a.error, len(a.rows), on),
    )

d.run("delete from events where items is not unset()", [], 0)
ok("nothing is left behind", d.run("select count(*) from events where items is not unset()").rows[0][0] == "0")
print("bad", bad)

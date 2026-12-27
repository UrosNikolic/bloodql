"""`match` by the search index and by BloodQL itself have to find the same documents."""

import sys
from driver import *

w = WHERE
d = Db()
bad = 0


def ids(where):
    a = d.run(f"select _id from customers where {where}", (), READ, 5000)
    return (a.error, None) if a.error else (None, {r[0] for r in a.rows})


for t in [
    "an",
    "ann",
    "Ann 80",
    "zoë",
    "ZOË",
    "zo",
    "zoe",
    "80",
    "8",
    "ann 8",
    "8 ann",
    "bob, ann!",
    "  ",
    "",
    "x" * 40,
    "ann " * 20 + "zoë",
    "o'neil",
    "-",
    "ann-80",
    "customer",
    "李",
    "Ünal",
    "ünal",
    "1 2 3",
]:
    q = t.replace("'", "''")
    e, a = ids(f"name match '{q}'")
    f, b = ids(f"case when name match '{q}' then 1 else 0 end = 1")
    g, n = ids(f"not (name match '{q}')")
    ok = (
        not e and not f and not g and a == b and len(a) + len(n) == total
        if (total := int(d.run("select count(*) from customers", (), READ).rows[0][0]))
        else False
    )
    bad += not ok
    print("ok " if ok else "BAD", repr(t[:20]), e or len(a), f or len(b), g or len(n), "" if ok or e or f else [sorted(a - b)[:2], sorted(b - a)[:2]])
for q in [
    "name match 'an' or points > 90",
    "name match 'an' or city like 'O%'",
    "(name match 'an' or city = 'Oslo') and points > 10",
    "name match 'an' and name match '80'",
]:
    e, a = ids(q)
    f, b = ids(
        q.replace("name match 'an'", "case when name match 'an' then 1 else 0 end = 1").replace(
            "name match '80'", "case when name match '80' then 1 else 0 end = 1"
        )
    )
    ok = not e and a == b
    bad += not ok
    print("ok " if ok else "BAD", q, e or len(a), f or len(b))
a = d.run("select email from customers where email match 'x'", (), READ)
print("no index:", a.error)
print("bad", bad)

d.close()
sys.exit(1 if bad else 0)

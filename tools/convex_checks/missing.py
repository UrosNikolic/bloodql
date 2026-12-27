"""Every way of asking whether a field is missing, in every place of a statement. The documents say what is true."""

import sys
from driver import *

d = Db()


def one(q):
    a = d.run(q, rows=5000)
    return a.error or [tuple(r) for r in a.rows]


n = lambda q: (lambda r: int(r[0][0]) if isinstance(r, list) else r)(one(q))
bad = 0
for t, f in [("customers", "address"), ("customers", "city"), ("customers", "points"), ("orders", "note"), ("everything", "anything")]:
    al = n(f"select count(*) from {t}")
    fields = one(f"select name from _convex_fields where tbl='{t}'")
    if not isinstance(fields, list) or (f,) not in [tuple(x) for x in fields]:
        continue
    gone = sum(1 for r in one(f"select shown({f}) from {t}") if str(r[0]).startswith("__CONVEX_PLACEHOLDER"))
    here = al - gone
    for q, want in [
        (f"where {f} is unset()", gone),
        (f"where {f} = unset()", gone),
        (f"where {f} is not unset()", here),
        (f"where {f} <> unset()", here),
        (f"where {f} != unset()", here),
        (f"where not ({f} is unset())", here),
        (f"where not {f} is unset()", here),
        (f"where shown({f}) is unset()", gone),
        (f"where shown({f}) is not unset()", here),
        (f"where {f} is unset() or 0", gone),
        (f"where {f} is unset() or {f} is not unset()", al),
        (f"where ({f} is unset()) = 1", gone),
        (f"where case when {f} is unset() then 1 else 0 end", gone),
        (f"where {f} IS /* c */ NOT\n unset( )", here),
        (f"where _id is not null and {f} is unset()", gone),
        (f"where _id is not null and {f} is not unset()", here),
    ]:
        got = n(f"select count(*) from {t} {q}")
        if got != want:
            bad += 1
            print("WRONG", t, q, "got", got, "want", want)
    for q, want in [
        (f"select sum({f} is unset()) from {t}", gone),
        (f"select sum({f} is not unset()) from {t}", here),
        (f"select count(*) from {t} a join {t} b on a._id=b._id where a.{f} is unset() and b.{f} is unset()", gone),
        (f"select count(*) from (select {f} is unset() as g from {t}) where g", gone),
        (f"select count(*) filter (where {f} is not unset()) from {t}", here),
    ]:
        got = n(q)
        if got != want:
            bad += 1
            print("WRONG", q, "got", got, "want", want)
    print(t, f, "all", al, "missing", gone)
a = one("select count(*) from customers c left join orders o on o.customer = c._id and 0 where o.note is unset()")
if a != [("0",)]:
    bad += 1
    print("WRONG left join", a)
for q in [
    "select count(*) from customers where unset() = city",
    "select count(*) from customers where city in ('Oslo', unset())",
    "select case city when unset() then 1 end from customers",
    "select count(*) from customers where unset() is city",
]:
    if "field first" not in str(one(q)):
        bad += 1
        print("NOT REFUSED", q, one(q))
for q in [
    "select count(*) from customers where city is distinct from unset()",
    "select count(*) from customers where city is not distinct from unset()",
    "select count(*) from customers where city = unset() or city='Oslo'",
    "select count(*) from customers where not city match 'x'",
    "select count(*) from customers where name match 'zoe'",
]:
    print(q[36:], one(q))
for q, want in [("select 'x is unset()'", "x is unset()"), ('select "x is unset()" from (select 1 as "x is unset()")', "1"), ("select 1 -- is unset()", "1")]:
    got = one(q)
    if got != [(want,)]:
        bad += 1
        print("WRONG", q, got)
print("bad", bad)

d.close()
sys.exit(1 if bad else 0)

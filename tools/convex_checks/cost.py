"""How much a statement reads is counted, and a filter without an index says so."""

import sys
import time
from driver import *

d = Db()
bad = 0


def look(sql, most=None, least=0, sifted=False, params=()):
    global bad
    a = d.run(sql, params)
    good = not a.error and a.sifted == sifted and a.looked >= least and (most is None or a.looked <= most)
    bad += not good
    print("ok " if good else "BAD", sql, "" if good else (a.error, a.looked, a.sifted, len(a.rows)))


all_of = int(d.run("select count(*) from orders").rows[0][0])
one = d.run("select _id, customer from orders limit 1").rows[0]
look("select * from orders limit 5", 200)
look("select sum(total) from orders", all_of, all_of)
look("select * from orders where _id = ?1", 1, 1, params=(one[0],))
look("select * from orders where customer = ?1", 60, 1, params=(one[1],))
look("select * from orders where status = 'paid' limit 3", 200, 3)
look("select * from orders where total > 5 limit 3", None, 3, True)
look("select * from orders where note is null limit 3", None, 3, True)
look("select count(*) from orders o join customers c on c._id = o.customer", None, all_of)
look("select 1", 0)
look("select name from _convex_functions", 0)
# The plan says the same in words, and nothing that only the engine understands.
for sql, words in (
    ("select * from orders where status = 'paid'", ["SEARCH orders USING INDEX by_status (status=?)"]),
    ("select * from orders where status = 'paid' and placed > 5 order by placed", ["SEARCH orders USING INDEX by_status_placed (status=? AND placed in a range)"]),
    ("select * from orders where _id = 'x'", ["SEARCH orders USING PRIMARY KEY (_id=?)"]),
    ("select * from customers where name match 'ann'", ["SEARCH customers USING SEARCH INDEX search_name (name MATCH ?)"]),
    ("select * from customers order by city", ["SCAN customers USING INDEX by_city"]),
    ("select * from orders where total > 5", ["SCAN orders"]),
    ("select * from orders o join customers c on c._id = o.customer", ["SCAN c", "SEARCH o USING INDEX by_customer (customer=?)"]),
):
    a = d.run("explain query plan " + sql, flags=1)
    got = [row[3] for row in a.rows]
    if got != words:
        bad += 1
        print("BAD the plan of", sql, "says", got, a.error)
# A query that keeps asking for parts of a table stops asking once the whole of it costs no more (CONVEX-47).
if WHERE == "local":
    d.run("drop table if exists bql_steps", flags=0)
    d.run("create table bql_steps", flags=0)
    d.run("insert into bql_steps (n) with recursive k(n) as (select 1 union all select n + 1 from k where n < 20000) select n from k", flags=0)
    for sql, most, seconds in (
        # Nothing finds `n`, so the first question scans it, the second one keeps all of it, and there is no third.
        ("select count(*) from orders o join bql_steps b on b.n = o.total", all_of * 2 + 40200, 8),
        # Thirty ids are asked for one by one, and 20,000 documents stay where they are.
        ("select count(*) from (select _id from bql_steps limit 30) a join bql_steps b on b._id = a._id", 500, 3),
        # Three thousand are not.
        ("select count(*) from (select _id from bql_steps limit 3000) a join bql_steps b on b._id = a._id", 24000, 6),
    ):
        began = time.monotonic()
        a = d.run(sql)
        took = time.monotonic() - began
        good = not a.error and a.looked <= most and took < seconds
        bad += not good
        print("ok " if good else "BAD", sql, "" if good else (a.error, a.looked, took))
    d.run("drop table bql_steps", flags=0)
# The next statement begins at nothing.
look("select * from orders where status = 'paid' limit 3", 200, 3)
d.close()
print("bad", bad)
sys.exit(1 if bad else 0)

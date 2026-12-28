"""How much a statement reads is counted, and a filter without an index says so."""

import sys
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
# The next statement begins at nothing.
look("select * from orders where status = 'paid' limit 3", 200, 3)
d.close()
print("bad", bad)
sys.exit(1 if bad else 0)

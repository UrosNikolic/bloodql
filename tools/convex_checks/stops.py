"""Stops statements at every moment of their life. Whatever was cut short, the next one works."""

import sys, threading, time
from driver import *

d = Db()
bad = 0
whole = d.run("select count(*) from customers")
assert not whole.error, whole.error
t = time.time()
d.run("select name from _convex_tables")
usual = max(time.time() - t, 0.02)
stopped = done = 0
for i in range(40 if WHERE == "local" else 24):
    # Tables are looked up again when they were last seen two seconds ago, or right after one was made.
    sql, flags = [
        ("select count(*) from _convex_tables", READ),
        ("create table bql_made", 0),
        ("select sum(length(name)) from bql_pace where n > 5", READ),
        ("drop table if exists bql_made", 0),
    ][i % 4]
    ticket = d.send(sql, flags=flags)
    timer = threading.Timer(usual * 1.6 * (i // 4) / (10 if WHERE == "local" else 6), L.bql_cancel, (d.id, ticket))
    timer.start()
    a = d.take()
    timer.join()
    stopped += a.status == 2
    done += a.status == 0
    b = d.run("select count(*) from customers")
    c = d.run("select count(*) from _convex_tables where name = 'customers'")
    if b.error or c.error or b.rows != whole.rows or c.rows != [["1"]]:
        bad += 1
        print("BAD", sql, a.status, a.error, "| then", b.error, c.error, b.rows, c.rows)
# What is only worked out on this computer stops as fast, and it is no use to cut the line for that.
for sql in (
    "with recursive n(i) as (select 1 union all select i + 1 from n where i < 400000000) select max(i) from n",
    "select count(*) from customers a, customers b, customers c, customers d where a.name < b.name and c.city < d.city",
):
    ticket = d.send(sql, flags=READ)
    time.sleep(0.6)
    t = time.time()
    L.bql_cancel(d.id, ticket)
    a = d.take()
    took = time.time() - t
    b = d.run("select count(*) from customers")
    if a.status != 2 or took > 0.3 or b.error or b.rows != whole.rows:
        bad += 1
        print("BAD a calculation goes on after a stop", a.status, a.error, round(took, 2), b.error)
print("ok " if not bad else "BAD", f"{stopped} stopped and {done} done, and the next statement always worked")
time.sleep(0.1)
a = d.run("drop table if exists bql_made", flags=0)
if a.error or d.run("select name from _convex_tables where name = 'bql_made'").rows:
    bad += 1
    print("BAD the table is still there", a.error)
d.close()
sys.exit(1 if bad else 0)

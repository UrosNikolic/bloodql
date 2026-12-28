"""A deploy key that may only read. Everything can be looked at, and every change says what the key lacks."""

import os, sys
import driver

KEY = os.environ.get("BLOODQL_CONVEX_READER", "")
if not KEY:
    print("There is no key here that only reads, so nothing was tried. It takes the secret of a server of our own.")
    sys.exit(0)
driver.KEY = KEY
from driver import *

d = Db()
bad = 0


def ok(what, good, said=""):
    global bad
    print("ok " if good else "BAD", what, said if not good else "")
    bad += not good


a = d.run("select count(*) from customers", (), READ)
ok("a table can be read", not a.error and int(a.rows[0][0]) > 0, a.error)
rights = [row[0] for row in d.run("select may from _convex_rights", (), READ).rows]
ok("the rights of the key", "ViewData" in rights and "WriteData" not in rights, rights)
reads = "select 1 from (select count(*) as n, sum(may in ('WriteData', 'All')) as writes from _convex_rights) where n > 0 and writes = 0"
ok("it is known as a key that reads", d.run(reads, (), READ).rows == [["1"]])
a = d.run("call shop:hello({ name: 'Ada' })")
ok("a query can be called", a.rows == [["Hello Ada"]], a.error)
for sql in (
    "update customers set name = 'x' where _id = (select _id from customers limit 1)",
    "insert into customers (name, email, city, points, vip) values ('x', 'x', 'x', 1, true)",
    "delete from customers where _id = (select _id from customers limit 1)",
    "call _convex:set_variable({ name: 'BQL_NONE', value: 'x' })",
    "call _convex:pause()",
):
    a = d.run(sql, (), 0)
    ok(sql[:60], a.code == "42501" and "deploy key" in (a.error or "") + (a.hint or "") and "Request ID" not in a.error, (a.code, a.error, a.hint))
ok("nothing changed", d.run("select count(*) from customers where name = 'x'", (), READ).rows == [["0"]])
print("bad", bad)
d.close()
sys.exit(1 if bad else 0)

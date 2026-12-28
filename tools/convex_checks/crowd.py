"""A project with many tables that no schema describes is looked at quickly, and what is known about them stays true (CONVEX-48)."""

import sys
import time
from driver import *

MANY = 48
d = Db()
bad = 0


def ok(what, good, why=""):
    global bad
    bad += not good
    print("ok " if good else "BAD", what, "" if good else why)


def fields(of, table):
    return [r[0] for r in of.run("select name from _convex_fields where tbl = ?1 order by name", (table,)).rows]


names = [f"bql_crowd_{i:02}" for i in range(MANY)]
try:
    for name in names:
        d.run(f"create table if not exists {name}", flags=0)
        d.run(f"insert into {name} (title, n) values ('one', 1)", flags=0)
    d.run("select count(*) from _convex_tables")
    began = time.monotonic()
    a = d.run("create table bql_crowd_new", flags=0)
    took = time.monotonic() - began
    ok("one more table is there soon", not a.error and took < (6 if WHERE == "cloud" else 1.5), (a.error, took))
    ok("the others kept their fields", all({"title", "n"} <= set(fields(d, name)) for name in names), "")
    ok("an empty one has none of its own", fields(d, "bql_crowd_new") == ["_creationTime", "_id"], fields(d, "bql_crowd_new"))
    d.run("insert into bql_crowd_new (later) values (5)", flags=0)
    ok("a field written here is known at once", "later" in fields(d, "bql_crowd_new"), fields(d, "bql_crowd_new"))
    d.run("update bql_crowd_00 set n = unset()", flags=0)
    ok("a field taken away here is gone", "n" not in fields(d, names[0]), fields(d, names[0]))
    d.run("drop table bql_crowd_01", flags=0)
    d.run("create table bql_crowd_01", flags=0)
    ok("a table made again knows nothing of the old one", fields(d, names[1]) == ["_creationTime", "_id"], fields(d, names[1]))
    # Another program adds a table, a document and a field, and the open connection finds each of them.
    e = Db()
    e.run("insert into bql_crowd_02 (title, colour) values ('two', 'red')", flags=0)
    a = d.run("select colour from bql_crowd_02 where title = 'two'")
    ok("a field that another connection wrote can be asked for", not a.error and a.rows == [["red"]], (a.error, a.rows))
    e.close()
finally:
    for name in [*names, "bql_crowd_new"]:
        d.run(f"drop table if exists {name}", flags=0)
left = [r[0] for r in d.run("select name from _convex_tables where name like 'bql_crowd%'").rows]
ok("nothing is left", not left, left)
d.close()
print("bad", bad)
sys.exit(1 if bad else 0)

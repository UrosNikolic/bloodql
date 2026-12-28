"""Functions that are called from SQL, and the lists of what the project has."""

from driver import *

d, bad = Db(), 0


def go(sql, error=None, want=None, flags=READ):
    """`want` is asked about the answer."""
    global bad
    a = d.run(sql, (), flags)
    ok = error in (a.error or "") if error else not a.error and (want is None or bool(want(a)))
    bad += not ok
    print("ok " if ok else "BAD", sql[:90], "->", (a.error or str(a.rows))[:160])


def cell(a, name):
    return a.rows[0][a.names.index(name)]


go("select count(*) from _convex_functions", want=lambda a: int(a.rows[0][0]) > 10)
go("select count(*) from _convex_arguments where function = 'shop:typed'", want=lambda a: int(a.rows[0][0]) > 2)
go("select count(*) from _convex_crons", want=lambda a: int(a.rows[0][0]) > 0)
go('call shop:hello({name: "Ann"})', want=lambda a: "Ann" in a.rows[0][0])
go("call shop:hello('{\"name\": \"it''s\"}');", want=lambda a: "it's" in a.rows[0][0])
go("call shop:list({city: 'Oslo'})", want=lambda a: a.rows and all(r[a.names.index("city")] == "Oslo" for r in a.rows))
go("call shop:list", want=lambda a: "_id" in a.names or a.rows)
go("call shop:page({paginationOpts: {numItems: 3, cursor: null}})", want=lambda a: a.rows)
go("call shop:typed({whole: 5})", want=lambda a: cell(a, "whole") == "5")
go("call shop:typed({whole: 5, raw: {$bytes: 'AAEC'}})", error="raw")
go("call shop:typed({whole: 5.5})", error="whole")
go("call shop:nothing()")
go("call shop:wrong()", error=" ")
go("call shop:nope()", error="shop:nope")
go("call shop:hello({nam: 1})", error="nam")
go("call shop:hello(5)", error=" ")
go("call counter/index:labels()")
go("call shop:later({ms: 1, name: 'x'})", error="only reads")
go("call shop:wait({ms: 300})", error="only reads")
go("select count(*) from customers", want=lambda a: a.rows == [["400"]])
print("bad", bad)
d.close()
sys.exit(1 if bad else 0)

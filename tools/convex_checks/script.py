"""Queries in JavaScript: what comes back, what is refused, and the place of a mistake."""

import sys
from driver import *

d = Db()
bad = 0


def run(q, rows=1000):
    # The place is only in the answer of the engine.
    keep = L.bql_free
    at = [0]

    def take():
        d.send(q, (), READ, rows, -1)
        while True:
            h = L.bql_take()
            if h:
                break
            L.bql_wait(200)
        a = Answer()
        a.at = L.bql_number(h, 9)
        a.error = text(L.bql_text, h, 0) or None
        a.hint = text(L.bql_text, h, 2) or None
        c = L.bql_number(h, 3)
        a.names = [text(L.bql_column_text, h, i, 0) for i in range(c)]
        a.types = [text(L.bql_column_text, h, i, 1) for i in range(c)]
        a.rows = [[text(L.bql_cell, h, y, x) for x in range(c)] for y in range(L.bql_number(h, 4))]
        keep(h)
        return a

    return take()


def ok(name, good, more=""):
    global bad
    if not good:
        bad += 1
        print("BAD", name, more)


def fails(q, why, where=None):
    a = run(q)
    at = q.encode()[a.at - 1 :].decode() if a.at else None
    ok(
        q[:60],
        a.error and why in a.error and "@@" not in a.error and (where is None or any((at or "").startswith(w) for w in where.split("|"))),
        (a.error, a.at, at and at[:20]),
    )


n = lambda q: len(run(q).rows)
ok("other letters", run('const žž = "日本😀"; return [žž, "é".length, "😀".length]').rows == [["日本😀"], ["1"], ["2"]])
ok("a query without collect", n('ctx.db.query("customers")') == 400)
ok("only as many as are shown", n('ctx.db.query("customers")') and len(run('ctx.db.query("customers")', 10).rows) == 10)
ok("one document", run('await ctx.db.query("customers").withIndex("by_email", q => q.eq("email", "c1@example.com")).unique();').rows[0][0].startswith("j"))
a = run('return [{ a: 1n, b: 1.5, c: true, d: "x", e: new Uint8Array([1,255]).buffer, f: [1], g: { h: 1 }, i: null }]')
ok(
    "every type",
    a.types == ["int64", "number", "boolean", "string", "bytes", "array", "object", "null"]
    and a.rows == [["1", "1.5", "true", "x", "x'01ff'", "[1]", '{"h":1}', None]],
    (a.types, a.rows),
)
ok("a single value", run("return 5").rows == [["5"]])
ok("nothing", run("return []").rows == [])
ok("a text with a semicolon", run('return "a;b"').rows == [["a;b"]])
ok("semicolons in an expression", run("await Promise.all([1,2].map(async x => { const y = x; return y; }));").rows == [["1"], ["2"]])
ok("a comment behind", run('await ctx.db.query("products").take(1); // done').rows != [])
ok("a whole module", len(run('export default query({ handler: async (ctx) => await ctx.db.query("products").take(2) })').rows) == 2)
ok("console first", run('console.log("hi"); return "x"').rows == [["x"]])
fails("return nothere.x", "nothere is not defined", "nothere")
fails('const x = { y: "y" }; return x.y + "y" + y + 1', "y is not defined", "y + 1")
fails('const žž = "日本";\n  const b = "😀" + nothere.x; return b', "nothere is not defined", "nothere")
fails('ctx.db.query("customers").withIndex("zz").take(1)', "zz not found", ".withIndex|withIndex|take")
fails("const a: number = 1; return a", "Missing initializer")
fails('return await ctx.db.insert("customers", {})', "not a function")
fails('return await ctx.db.delete("x")', "not a function")
fails("while (true) {}", "timed out")
fails('return await ctx.runMutation("shop:rename", {})', "not a function")
fails("throw new Error('mine')", "mine", "new Error|Error")
fails("return new Date()", "not a supported Convex type")
fails('return (await fetch("http://127.0.0.1:1/")).status', "")
fails('return await Convex.asyncSyscall("1.0/insert", JSON.stringify({table:"customers",value:{name:"written"}}))', "")
ok("nothing was written", run('return (await ctx.db.query("customers").collect()).length').rows == [["400"]])
print("bad", bad)

d.close()
sys.exit(1 if bad else 0)

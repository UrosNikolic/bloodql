"""Values that are filled into the call of a function, and functions that run as somebody."""

import sys, json
from driver import *

d = Db()
bad = 0
OUT = "\0unset"


def go(sql, params=(), want=None, error=None, flags=READ):
    global bad
    a = d.run(sql, params, flags)
    got = a.error if a.error else {n: v for n, v in zip(a.names, a.rows[0])} if a.rows else None
    good = (error is not None and a.error and error in a.error) or (
        error is None and not a.error and all((got or {}).get(k) == v for k, v in (want or {}).items()) and (want is None or set(want) == set(got or {}))
    )
    if not good:
        bad += 1
        print("BAD", sql, params, "\n  got ", got, "\n  want", want or error)


T = "call shop:typed({ whole: ?1, status: ?2, raw: ?3 })"
go(T, ("5", OUT, OUT), {"whole": "5"})
go(T, ("5", "new", OUT), error="ReturnsValidationError: Object contains extra field `status`")
go(T, ("9007199254740993", "paid", "x'00ff'"), error="ReturnsValidationError")
go("call shop:typed({ whole: ?1 })", ("9007199254740993",), {"whole": "9007199254740993"})
go("call shop:typed({whole:?1,raw:?2,status:?3})", ("5", OUT, "new"), error="ReturnsValidationError")
go(T, ("5", "neww", OUT), error="ArgumentValidationError")
go(T, ("5", OUT, "zz"), error="raw")
go("call shop:typed({ status: ?1, whole: ?2 })", (OUT, "-3"), {"whole": "-3"})
go("call shop:typed({ status: ?1, whole: 4 })", (OUT,), {"whole": "4"})
go('call shop:typed({ "whole": ?1 })', ("1",), {"whole": "1"})
go("call shop:typed({ whole: ?1 })", ("abc",), error="whole")
go("call shop:typed({ whole: ?1 })", ("1.5",), error="whole")
go("call shop:typed({ whole: ?1 })", (), error="missing")
go("call shop:typed({ whole: ?2 })", ("1",), error="missing")
go("call shop:typed({ whole: ?1 })", (OUT,), error="whole")
for text in ("Ann", "it's", "5", "true", "null", 'say "hi"', "a\\b", "?1", "{x}", "ünï ✓", "", "line\nbreak", '"5"'):
    a = d.run("call shop:hello({ name: ?1 })", (text,))
    got = a.rows[0][0] if a.rows else a.error
    if got != "Hello " + text:
        bad += 1
        print("BAD hello", repr(text), repr(got))
a = d.run("call shop:list({ city: ?1 })", ("Oslo",))
b = d.run("call shop:list({ city: ?1 })", (OUT,))
c = d.run('call shop:list({ city: "Oslo" })')
if a.error or b.error or a.rows != c.rows or b.rows == a.rows:
    bad += 1
    print("BAD list", a.error, b.error, len(a.rows), len(b.rows))
a = d.run("call shop:page({ paginationOpts: { numItems: ?1, cursor: ?2 } })", ("3", None))
if a.error or len(a.rows) not in (1, 3):
    bad += 1
    print("BAD page", a.error, len(a.rows))
for sql, p in (
    ("call shop:whoami() as 'ann'", ()),
    ('call shop:whoami({}) as { subject: "ann", name: "Ann Ö" }', ()),
    ("call shop:whoami({}) as { subject: ?1 };", ("ann",)),
    ("call shop:whoami({}) -- why\n as\n 'ann'", ()),
    ("call shop:whoami({ x: ?2 }) as ?1", ("ann", "( as")),
):
    a = d.run(sql, p)
    r = dict(zip(a.names, a.rows[0])) if a.rows else {}
    print("  ", sql.replace("\n", " "), a.error or r)
    if a.error or r.get("subject") != "ann":
        bad += 1
        print("BAD who")
a = d.run("call shop:whoami()")
print("   nobody", a.error or a.rows, a.names)
if a.error or "ann" in str(a.rows):
    bad += 1
    print("BAD somebody stayed")
for w in ("", "5", "{}", "{ name: 'x' }", "''"):
    go("call shop:whoami() as " + w, error="Say who")
go("call shop:whoami() assume 'x'", error="object")
go("call shop:whoami(1", error="object")
go("call shop:hello({ name: \"as (\" }) as 'b'")
for text, want in (
    ("5n", "5"),
    ("-9007199254740993n", "-9007199254740993"),
    ("5, // it's why ) }\n", "5"),
    ("/* } */ 6n", "6"),
    ("7, status: undefined", "7"),
    ("8, raw: undefined, status: undefined,", "8"),
    ("9 -- why\n", "9"),
):
    go("call shop:typed({ whole: " + text + " })", (), {"whole": want})
go('call shop:typed({ whole: 5n, raw: Bytes("AAEC") })', error="ReturnsValidationError: Object contains extra field `raw`")
go("call shop:typed({ whole: undefined })", error="whole")
go('call shop:typed({ whole: 5n, raw: Bytes("A") })', error="base64")
go("call shop:typed({ whole: 5nn })", error="object")
go("call shop:hello({ name: \"5n // undefined ?1 Bytes('x')\" })", ("z",), {"value": "Hello 5n // undefined ?1 Bytes('x')"})
print("bad", bad)

d.close()
sys.exit(1 if bad else 0)

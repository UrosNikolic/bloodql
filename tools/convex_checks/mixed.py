"""Fields that hold several types: what is written, how it is shown, and that it stays the same when it is saved again."""

import json
import re
import sys
from driver import *

d, bad = Db(), 0


def go(s, p=(), **k):
    print("==", s, p)
    show(d.run(s, p, **k), 40, 60)


go("select n, typeof(n) t, count(*) from loose group by n, t limit 30")
go("select _id, n from loose where typeof(n) = 'text' limit 12")
id = d.run("select _id from loose order by _creationTime limit 1").rows[0][0]
old = d.run("select n from loose where _id = ?", (id,)).rows[0][0]
for put, want in [
    ('"5"', '"5"'),
    ("5", "5"),
    ("5n", "5n"),
    ('"5n"', '"5n"'),
    ("-9223372036854775808n", "-9223372036854775808n"),
    ("9223372036854775808n", "9223372036854775808n"),
    ("true", "true"),
    ('"true"', '"true"'),
    ("[1,2]", "[1,2]"),
    ('"[1,2]"', '"[1,2]"'),
    ("hello", "hello"),
    ('"\\"x\\""', '"\\"x\\""'),
    ("1e300", "1e+300"),
    ("-0", "-0.0"),
    ("x'00ff'", "x'00ff'"),
    ("\"x'00ff'\"", "\"x'00ff'\""),
    ("null", '"null"'),
    ("Infinity", "Infinity"),
    ('"NaN"', '"NaN"'),
]:
    r = d.run("update loose set n = ? where _id = ?", (put, id), flags=0)
    got = d.run("select n from loose where _id = ?", (id,)).rows
    r2 = d.run("update loose set n = ? where _id = ?", (got[0][0], id), flags=0)
    again = d.run("select n from loose where _id = ?", (id,)).rows[0][0]
    bad += not (got[0][0] == want and again == want)
    print("ok " if got[0][0] == want and again == want else "BAD", put, "->", got[0][0], "->", again, r.error or r2.error or "")

print("-- written in SQL")
for put, want in [
    ("'5'", '"5"'),
    ("5", "5"),
    ("json('5')", "5"),
    ('json(\'{"$integer":"5"}\')', "5n"),
    ("'5n'", '"5n"'),
    ("json('true')", "true"),
    ("'true'", "true"),
    ("json('[1]')", "[1]"),
    ("'[1]'", "[1]"),
    ("'\"[1]\"'", '"[1]"'),
    ("'abc'", "abc"),
    ("x'00'", "x'00'"),
    ("'x''00'''", "\"x'00'\""),
    ("null", None),
    ("unset()", None),
    ("'NaN'", "NaN"),
]:
    r = d.run(f"update loose set n = {put} where _id = ?", (id,), flags=0)
    got = d.run("select n from loose where _id = ?", (id,)).rows[0][0]
    bad += not (got == want)
    print("ok " if got == want else "BAD", put, "->", got, "wanted", want, r.error or "")
r = d.run("update loose set n = ? where _id = ?", (old, id), flags=0)
print("put back", old, d.run("select n from loose where _id = ?", (id,)).rows)

print("-- a filter by each value, written the way app/menu.blood does")
for column in ("any", "either"):
    seen = d.run(f'select _id, "{column}" from everything where "{column}" is not null').rows
    for id, value in seen:
        said, left = "'" + value.replace("'", "''") + "'", f'"{column}"'
        if "\0" in value:
            said = f"cast(x'{value.encode().hex()}' as text)"
        word = json.loads(value) if value[:1] == '"' else None
        bare = value[:-1] if value.endswith("n") else value
        if re.fullmatch(r"[-+]?\d+", bare):
            said = bare
        elif word is not None and word not in ("true", "false") and word[:1] not in ("[", "{"):
            said = "'" + word.replace("'", "''") + "'"
        elif word is not None or value in ("true", "false"):
            left = f'shown("{column}")'
        elif value in ("Infinity", "-Infinity", "NaN"):
            left = f'shown("{column}")'
        elif (column == "any" and value.startswith("x'")) or re.fullmatch(r"-?\d[\d.]*(e[-+]?\d+)?", value):
            said = value
        r = d.run(f'select _id from everything where {left} = {said}')
        if [id] not in [list(one) for one in r.rows]:
            bad += 1
            print("BAD", column, value, left, said, r.error or len(r.rows))
print("bad", bad)
d.close()
sys.exit(1 if bad else 0)

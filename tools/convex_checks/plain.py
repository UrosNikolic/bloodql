"""What is not there is said in the words of Convex, and a text between double quotes gets the right advice."""

import sys
from driver import *

d = Db()
bad = 0
for sql, want, hint in [
    ("select nope from customers", 'There is no field "nope" here.', None),
    ("select customers.nope from customers", 'There is no field "customers.nope" here.', None),
    ("select * from nope", 'There is no table "nope".', None),
    ("select foo(1)", 'SQL has no function "foo".', "Functions of the project run with call, such as call shop:list({})."),
    ('select name from customers where city = "Oslo"', "There is no field \"Oslo\" here. A text goes between single quotes, such as 'Oslo'.", None),
    ("select name from customers whre 1", 'near "1": syntax error', None),
]:
    a = d.run(sql)
    if a.error != want or (hint and a.hint != hint) or a.rows:
        bad += 1
        print("WRONG", sql, a.error, a.hint)
# A number is never compared with a text without a word.
L.bql_listen(d.id, 1)
for sql, want in [
    ("select name from customers where _creationTime > '2026-12-28'", "_creationTime holds numbers, and '2026-12-28' is a text. For a date, write moment(_creationTime) > '2026-12-28'."),
    ("select name from customers where _creationTime = 'soon' or _creationTime < 'soon'", "_creationTime holds numbers, so it cannot be compared with the text 'soon'."),
    ("select name from customers where city = 5", ""),
    ("select name from customers where city = 'Oslo' and _creationTime > 5 and points > '5'", ""),
    ("select name from customers where moment(_creationTime) > '2026-12-28'", ""),
]:
    a = d.run(sql)
    said = (text(L.bql_said, d.id) or "").strip("\x1e")[1:]
    if a.error or said != want:
        bad += 1
        print("WRONG", sql, a.error, said)
print("bad", bad)
d.close()
sys.exit(1 if bad else 0)

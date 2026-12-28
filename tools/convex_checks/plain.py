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
print("bad", bad)
d.close()
sys.exit(1 if bad else 0)

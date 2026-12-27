"""Every value as it is shown has to find its own document again, the way the app looks for it before it saves."""

import sys
from driver import *

d = Db()
bad = n = 0
for t in ("everything", "loose", "customers", "orders", "products", "events"):
    a = d.run(f'select * from "{t}" limit 400')
    names = a.names
    at = names.index("_id")
    seen = set()
    for i, name in enumerate(names):
        for r in a.rows:
            if (i, r[i]) in seen:
                continue
            if len([1 for s in seen if s[0] == i]) > 60:
                break
            seen.add((i, r[i]))
            n += 1
            q = d.run(
                f'select count(*) from "{t}" where "_id" = ? and shown("{name}") is '
                + ("?" if r[i] is not None else "coalesce(?,unset())")
                + (f' or "_id" = ? and "{name}" is null' if r[i] is None else ""),
                (r[at], r[i]) + ((r[at],) if r[i] is None else ()),
            )
            if q.error or q.rows[0][0] != "1":
                bad += 1
                print("BAD", t, name, repr(r[i])[:70], q.error or "") if bad < 40 else None
print(n, "values, bad", bad)

d.close()
sys.exit(1 if bad else 0)

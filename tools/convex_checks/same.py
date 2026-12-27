"""Every value as it is shown has to find its own document again, the way the app looks for it before it saves."""

import sys
from driver import *

first = Db()
asks, wrong = [], []
for t in ("everything", "loose", "customers", "orders", "products", "events"):
    a = first.run(f'select * from "{t}" limit 400')
    at = a.names.index("_id")
    for i, name in enumerate(a.names):
        seen = {}
        for r in a.rows:
            if len(seen) <= 60:
                seen.setdefault(r[i], r[at])
        for value, id in seen.items():
            own = "?" if value is not None else "coalesce(?,unset())"
            also = f' or "_id" = ? and "{name}" is null' if value is None else ""
            asks.append(
                (
                    t,
                    name,
                    value,
                    f'select count(*) from "{t}" where "_id" = ? and shown("{name}") is {own}{also}',
                    (id, value) + ((id,) if value is None else ()),
                )
            )
n = len(asks)

# Ten statements go together, on as many sessions as a person may have open. One thread takes all of the answers, since they
# come in one line for everybody.
all, waiting = [first] + [Db() for _ in range(5)], {}
for one in all[1:]:
    one.run("select 1")


def feed(d):
    if asks:
        some = [asks.pop() for _ in range(min(10, len(asks)))]
        waiting[d.id] = some
        d.send([(one[3], one[4], -1) for one in some], flags=READ | EACH)


for d in all:
    feed(d)
while waiting:
    h = L.bql_take()
    if not h:
        L.bql_wait(200)
        continue
    whose, more = L.bql_number(h, 0), L.bql_number(h, 11)
    a = first.read(h)
    some = waiting[whose]
    part = some.pop(0)
    if a.error or a.rows[0][0] != "1":
        wrong.append(part)
        print("BAD", part[0], part[1], repr(part[2])[:70], a.error or "") if len(wrong) < 40 else None
    if a.error or not more:
        del waiting[whose]
        asks.extend(some)
        feed(next(d for d in all if d.id == whose))
print(n, "values, bad", len(wrong))
for d in all:
    d.close()
sys.exit(1 if wrong else 0)

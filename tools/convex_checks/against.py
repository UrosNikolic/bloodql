"""Random SQL through the engine and through plain SQLite over the same documents: against.py HOW_MANY SEED"""

import sys, sqlite3, random, json, math, time, base64, struct
from seed import *
from driver import *

many, sd = int(sys.argv[1]), int(sys.argv[2])
S = server()
d = Db()
r = random.Random(sd)


def yes_lists(s):
    # A yes is asked for with true and with 'true', in a list as well.
    import re

    return re.sub(
        r"""("vip"|"yes") (not in|in) \(([^()]*)\)""",
        lambda m: f"{m[1]} {m[2]} ({m[3].replace(chr(39) + 'true' + chr(39), '1').replace(chr(39) + 'false' + chr(39), '0')})",
        s,
    )


def un(v):
    if isinstance(v, dict) and len(v) == 1:
        k, x = next(iter(v.items()))
        if k == "$integer":
            return ("w", struct.unpack("<q", base64.b64decode(x))[0])
        if k == "$float":
            return struct.unpack("<d", base64.b64decode(x))[0]
        if k == "$bytes":
            return base64.b64decode(x)
    return v


def num(x):
    if x == 0 and math.copysign(1, x) < 0:
        return "-0"
    for p in (15, 16, 17):
        t = "%.*g" % (p, x)
        if float(t) == x:
            return t


def plain(v, ints):
    u = un(v)
    if isinstance(u, tuple):
        return str(u[1]) if ints else '{"$integer":"%d"}' % u[1]
    if isinstance(v, dict):
        if v is not u:
            return json.dumps(v, separators=(",", ":"))
        return "{" + ",".join(json.dumps(k, ensure_ascii=False) + ":" + plain(x, ints) for k, x in v.items()) + "}"
    if isinstance(v, list):
        return "[" + ",".join(plain(x, ints) for x in v) + "]"
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, (int, float)):
        return num(float(v))
    return json.dumps(v, ensure_ascii=False)


def sql(v, typ, ints=False):
    u = un(v)
    if u is None:
        return None
    if isinstance(u, tuple):
        return u[1]
    if isinstance(u, bytes):
        return u
    if isinstance(u, bool):
        return int(u) if typ == "boolean" else ("true" if u else "false")
    if isinstance(u, (int, float)):
        return "NaN" if math.isnan(u) else float(u)
    if isinstance(u, str):
        return u
    return plain(v, ints)


truth = sqlite3.connect(":memory:")
truth.create_function("unset", 0, lambda: None)
T = {}
for t in ("customers", "orders", "products", "everything", "events", "loose"):
    docs = allof(S, t)
    d.run(f"select * from {t}")
    a = d.run(f"select * from {t} limit 0")
    assert not a.error, a.error
    own = {"loose": {"name_2": "name"}}.get(t, {})
    aff = lambda x: "TEXT" if x in ("string", "id") else "REAL" if x == "number" else "INTEGER" if x in ("int64", "boolean") else ""
    truth.execute(f"create table {t}(" + ",".join(f'"{n}" {aff(y)}' for n, y in zip(a.names, a.types)) + ")")
    rows = [[sql(x.get(own.get(n, n)), y, n == "object") for n, y in zip(a.names, a.types)] for x in docs]
    truth.executemany(f"insert into {t} values(" + ",".join("?" * len(a.names)) + ")", rows)
    T[t] = (a.names, a.types, rows)
print({t: len(v[2]) for t, v in T.items()})


def lit(v):
    if v is None:
        return "null"
    if isinstance(v, bytes):
        return "x'" + v.hex() + "'"
    if isinstance(v, str):
        return "'" + v.replace("'", "''") + "'" if "\0" not in v else "'z'"
    if isinstance(v, float):
        return "9e999" if v == math.inf else "-9e999" if v == -math.inf else repr(v)
    return str(v) if v != -(2**63) else "(-9223372036854775807-1)"


q = lambda n: '"' + n + '"'


def pred(t, pre=""):
    n, y, rows = T[t]
    i = r.randrange(len(n))
    c = pre + q(n[i])
    v = lambda: lit(r.choice(rows)[i] if r.random() < 0.85 else r.choice([None, 5, 5.0, 0, -0.0, "5", "true", "a", 7.5, 2**53 + 1, 2.0**60, b"\0", 1e300]))
    k = r.randrange(12)
    if k < 5:
        return f"{c} {r.choice(['=', '=', '=', '<', '<=', '>', '>=', '<>', 'is'])} {v()}"
    if k == 5:
        return f"{c} is null"
    if k == 6:
        return f"{c} is not null"
    if k == 7:
        return f"{c} in ({v()},{v()},{v()})"
    if k == 8:
        return f"{c} between {v()} and {v()}"
    if k == 9:
        return f"{c} like {lit(r.choice(['%a%', 'N1%', '%5', '_n%']))}"
    if k == 10:
        return f"({pred(t, pre)} or {pred(t, pre)})"
    return f"{c} collate nocase = {v()}"


def cond(t, pre=""):
    p = [pred(t, pre) for _ in range(r.choice([0, 1, 1, 1, 2, 2, 3]))]
    return " where " + " and ".join(p) if p else ""


def order(t, must, pre=""):
    n = T[t][0]
    o = [pre + q(r.choice(n)) + r.choice(["", " desc", " nulls last", ""]) for _ in range(r.choice([0, 1, 1, 2]))]
    if must or o:
        o.append(pre + "_id" + r.choice(["", " desc"]))
    return " order by " + ", ".join(o) if o else ""


LINK = [
    ("orders", "customers", "a.customer = b._id"),
    ("events", "customers", "a.who = b._id"),
    ("events", "orders", 'a."order" = b._id'),
    ("customers", "orders", "b.customer = a._id"),
    ("everything", "everything", "a.link = b._id"),
]


def make():
    k = r.randrange(10)
    t = r.choice(list(T))
    if k < 6:
        lim = r.random() < 0.5
        s = f"select {r.choice(['*', '*', '_id', q(r.choice(T[t][0])) + ', _id'])} from {t}{cond(t)}{order(t, lim)}"
        if lim:
            s += f" limit {r.choice([1, 3, 10, 100, 500])}" + (f" offset {r.choice([0, 1, 7, 100, 390])}" if r.random() < 0.6 else "")
        return s
    if k == 6:
        return f"select count(*), count({q(r.choice(T[t][0]))}), min({q(r.choice(T[t][0]))}), max({q(r.choice(T[t][0]))}) from {t}{cond(t)}"
    if k == 7:
        c = q(r.choice(T[t][0]))
        return f"select {c}, count(*) from {t}{cond(t)} group by {c} order by 1, 2"
    if k == 8:
        c = q(r.choice(T[t][0]))
        return f"select distinct {c} from {t}{cond(t)}"
    a, b, on = r.choice(LINK)
    lim = r.random() < 0.5
    s = f"select a._id, b._id, a.{q(r.choice(T[a][0]))}, b.{q(r.choice(T[b][0]))} from {a} a {r.choice(['join', 'left join'])} {b} b on {on}{cond(a, 'a.')}"
    return s + (" order by a._id, b._id limit 20" if lim else "")


def same(x, y):
    if isinstance(x, str):
        if isinstance(y, int) and x[-1:] == "n" and x[:-1] == str(y):
            return True
        if isinstance(y, str) and x[:1] == '"' and x != y:
            try:
                return json.loads(x, strict=False) == y
            except ValueError:
                return False
    if x is None or y is None:
        return x is None and y is None
    if isinstance(y, bytes):
        return x.lower() == "x'" + y.hex() + "'"
    if isinstance(y, (int, float)):
        if x in ("true", "false"):
            return int(x == "true") == y
        try:
            return float(x) == float(y) and (not isinstance(y, int) or abs(y) < 2**53 or x == str(y))
        except ValueError:
            return False
    return x == y


bad = 0
t0 = time.time()
slow = []


def norm(v):
    return "" if v is None else v


for i in range(many):
    s = make()
    a = d.run(s, rows=100000)
    try:
        want = truth.execute(yes_lists(__import__("re").sub(r"""("vip"|"yes") (=|<>|is|<|<=|>|>=) 'true' """, r"\1 \2 1 ", s + " "))).fetchall()
        err = None
    except sqlite3.Error as e:
        want, err = None, str(e)
    if a.error or err:
        if bool(a.error) != bool(err):
            bad += 1
            print("ERR", s, "\n   engine:", a.error, "\n   sqlite:", err)
        continue
    slow.append((a.ms, s))
    got = a.rows
    ok = len(got) == len(want)
    if ok and " order by " in s and " group by " not in s:
        ok = all(same(x, y) for g, w in zip(got, want) for x, y in zip(g, w))
    elif ok:
        f = lambda y, g: next((k for k, w in enumerate(y) if all(same(p, q) for p, q in zip(g, w))), None)
        left = list(want)
        if len(left) <= 900:
            for g in got:
                k = f(left, g)
                if k is None:
                    ok = False
                    break
                left.pop(k)
    if not ok:
        bad += 1
        if bad <= 8:
            print("DIFF", s, "\n   engine", len(got), got[:3], "\n   sqlite", len(want), want[:3])
slow.sort(reverse=True)
print(f"{many} statements, {bad} differ, {time.time() - t0:.1f} s")
print("slowest", [(round(m), q[:200]) for m, q in slow[:4]])

d.close()
sys.exit(1 if bad else 0)

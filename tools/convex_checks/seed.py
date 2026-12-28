"""Fills a Convex deployment with awkward data, always the same."""

import os, random, sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from convex_lab import *


def server():
    return Convex(os.environ["BLOODQL_CONVEX"], os.environ["BLOODQL_CONVEX_KEY"])


def clear(c, t, component=None):
    cur = None
    while True:
        try:
            g = c.system("frontend/clearTablePage", {"tableName": t, "cursor": cur, "componentId": component}, "mutation")
        except Exception as e:
            # A table without a schema is gone after a backup without it was restored.
            if "by_creation_time not found" in str(e):
                return
            raise
        if not g["hasMore"]:
            return
        cur = g["continueCursor"]


def allof(c, t, component=None):
    out, cur = [], None
    while True:
        g = c.page(t, 8000, cur, component)
        out += g["page"]
        if g["isDone"]:
            return out
        cur = g["continueCursor"]


def fill(c, n=400):
    r = random.Random(7)
    for t in ("customers", "orders", "products", "everything", "events", "loose"):
        clear(c, t)
    cities = ["Turin", "Oslo", "São Paulo", "Ño", "turin", "", "東京", 'Quo"te', "back\\slash", "new\nline", "O'Hara", "100%", "under_score"]
    P = [
        {
            "name": f"Product {i}",
            "price": r.choice([0.0, -0.0 if False else 0.0, 1.5, 9.99, 12.0, 1e21, -3.25, round(r.random() * 100, 2)]),
            "tags": r.sample(["a", "b", "ü", '"q"'], r.randint(0, 3)),
            "stock": whole(r.choice([0, 5, -1, 2**62, -(2**63), 2**63 - 1, r.randint(0, 99)])),
            **({"taste": [r.random() for _ in range(4)]} if i % 3 else {}),
        }
        for i in range(40)
    ]
    c.add("products", P)
    C = []
    for i in range(n):
        d = {
            "name": r.choice(["Ann", "Bob", "Zoë", "ann", "Élodie", "李雷"]) + f" {r.randint(0, n // 4)}",
            "email": f"c{i}@example.com",
            "vip": r.random() < 0.3,
        }
        if r.random() < 0.8:
            d["city"] = r.choice(cities)
        if r.random() < 0.7:
            d["points"] = whole(r.choice([0, 1, 5, -7, 2**60, 2**60 + 1, r.randint(-50, 50)]))
        if r.random() < 0.5:
            d["address"] = {"street": f"Main {i}", **({"zip": str(10000 + i)} if i % 2 else {})}
        C.append(d)
    c.add("customers", C)
    ci = [d["_id"] for d in allof(c, "customers")]
    pi = [d["_id"] for d in allof(c, "products")]
    O = []
    for i in range(n * 2):
        d = {
            "customer": r.choice(ci),
            "products": r.sample(pi, r.randint(0, 4)),
            "status": r.choice(["new", "paid", "shipped"]),
            "total": r.choice([0.0, 5.0, 7.5, round(r.random() * 500, 2)]),
            "placed": 1.7e12 + r.randint(0, 10**9),
        }
        x = r.random()
        if x < 0.3:
            d["note"] = None
        elif x < 0.6:
            d["note"] = r.choice(["", "hi", "null", "NULL", "true"])
        if r.random() < 0.5:
            d["rating"] = float(r.choice([1, 2, 3]))
        O.append(d)
    c.add("orders", O)
    oi = [d["_id"] for d in allof(c, "orders")]
    E = [{"kind": "login", "who": r.choice(ci)} if r.random() < 0.5 else {"kind": "sale", "order": r.choice(oi), "amount": float(r.randint(1, 9))} for _ in range(60)]
    # Ids inside lists and objects, chosen apart so that everything else stays as it was.
    more = random.Random(41)
    for d in E:
        if d["kind"] == "sale" and more.random() < 0.7:
            d["items"] = [{"product": x, "amount": float(more.randint(1, 5))} for x in more.sample(pi, more.randint(0, 3))]
            d["about"] = more.choice([ci, oi])[more.randint(0, 99)]
            d["by"] = {"who": more.choice(ci)}
            d["seen"] = {x: more.random() < 0.5 for x in more.sample(ci, more.randint(0, 2))}
    c.add("events", E)
    odd = [float("nan"), float("inf"), float("-inf"), -0.0]
    E = [{"what": "empty"}, {"what": "null", "nothing": None, "any": None}] + [{"what": f"odd {i}", "real": real(x), "any": real(x)} for i, x in enumerate(odd)]
    E += [{"what": "real", "real": x, "any": x, "either": x} for x in (0.0, 5.0, 7.5, 1e300, 5e-324, 0.1 + 0.2, 123456789.125)]
    E += [{"what": "whole", "whole": whole(x), "any": whole(x), "either": whole(x)} for x in (0, 5, -5, 2**63 - 1, -(2**63), 2**53 + 1)]
    E += [
        {"what": "text", "text": x, "any": x, "either": x}
        for x in ("", "5", "true", "null", "[1]", '{"a":1}', "héllo\u2028", "a\u0000b", "\U0001f9db", "  ", "x'00'")
    ]
    E += [{"what": "bytes", "raw": raw(x), "any": raw(x)} for x in (b"", b"\0", b"\xff\xfe\x00\x10", bytes(range(256)))]
    E += [{"what": "yes", "yes": x, "any": x} for x in (True, False)]
    E += [{"what": "list", "list": x, "any": x} for x in ([], [1.0, whole(1), "a", None, True, raw(b"z"), real(float("nan"))], [[[]]], [{"a": [whole(5)]}])]
    E += [
        {"what": "object", "object": {"a": 1.0}, "any": {"deep": {"er": {"n": whole(5), "f": 5.0}}, "": 1.0, "a b": 2.0}},
        {"what": "object", "object": {"a": 2.5, "b": [whole(1), whole(2)]}, "record": {"x": 1.0, "y y": 2.0}},
        {"what": "literal", "whole_literal": whole(7)},
    ]
    c.add("everything", E)
    ei = [d["_id"] for d in allof(c, "everything")]
    c.system("frontend/patchDocumentsFields", {"table": "everything", "componentId": None, "ids": ei[:5], "fields": {"link": ei[7]}}, "mutation")
    c.add(
        "loose",
        [
            {**({"n": x} if x != "no" else {}), "i": float(i), **({"rare": True} if i == 150 else {}), "Name": f"N{i}", "name": f"n{i}"}
            for i, x in enumerate(
                (
                    [
                        "no",
                        None,
                        whole(5),
                        5.0,
                        7.5,
                        whole(1000),
                        whole(-1),
                        "5",
                        "abc",
                        True,
                        False,
                        [1.0],
                        {"a": 1.0},
                        raw(b"\1"),
                        0.0,
                        real(-0.0),
                        real(float("nan")),
                    ]
                    * 20
                )[:300]
            )
        ],
    )


if __name__ == "__main__":
    fill(server())

"""Copies tables from one deployment of Convex into another one through the program itself. Documents keep their ids there, so links go on working."""

import json, os, re, sys, tempfile, time
from seed import *

import arriving, convex_lab, files

A = server()
TWIN, KEY = os.environ.get("BLOODQL_CONVEX_TWIN", ""), os.environ.get("BLOODQL_CONVEX_TWIN_KEY", "")
if not TWIN:
    print("There is no second deployment, so nothing was copied. BLOODQL_CONVEX_TWIN and BLOODQL_CONVEX_TWIN_KEY tell of one that may be emptied.")
    sys.exit(0)
B = convex_lab.Convex(TWIN, KEY)
OURS = {
    "customers",
    "orders",
    "products",
    "everything",
    "events",
    "loose",
    "bql_check",
    "bql_pace",
    "bql_made",
    "bql_shops",
    "bql_sales",
    "bql_first",
    "bql_more",
}
HOME = tempfile.mkdtemp(prefix="bloodql-", dir=os.environ.get("BLOODQL_FOLDER"))
TABLES = ("customers", "orders", "products", "loose", "everything")
bad = 0


def ok(what, cond, more=""):
    global bad
    bad += not cond
    print("ok " if cond else "BAD", what, "" if cond else str(more)[:1200], flush=True)


def docs(c, t):
    return sorted(json.dumps(d, sort_keys=True) for d in allof(c, t))


def numbers(c):
    return {name: int(n) for n, name in c.system("frontend/getTableMapping", {"componentId": None}).items() if name[0] != "_"}


def links(c):
    """How many orders point at a customer that is there."""
    there = {d["_id"] for d in allof(c, "customers")}
    return sum(d["customer"] in there for d in allof(c, "orders") if "customer" in d)


def main():
    strange = set(B.tables()) - OURS
    if strange:
        print(f"BAD the second deployment has {sorted(strange)[0]}, which these checks did not make, so nothing was touched")
        sys.exit(1)
    env = arriving.settle(HOME)
    with open(f"{HOME}/config/connections.toml", "a") as f:
        for name, url, key in (("first", os.environ["BLOODQL_CONVEX"], os.environ["BLOODQL_CONVEX_KEY"]), ("second", TWIN, KEY)):
            with open(f"{HOME}/{name}.key", "w") as k:
                k.write(key)
            os.chmod(f"{HOME}/{name}.key", 0o600)
            f.write(
                f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "convex"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\nhost = "{url}"\npassword_from = "cat {HOME}/{name}.key"\n'
            )
    person = arriving.Person(f"{HOME}/config")
    agent = files.Agent(env)

    # Without a schema, and with tables of other names made first, so that the numbers of the tables are not the same.
    B.push(*convex_lab.project([], False))
    if B.tables():
        B.drop(B.tables())
    began = time.time()
    good, text = agent.tool("copy_tables", connection="first", tables=", ".join(TABLES), to="second", reason="check")
    want = {t: docs(A, t) for t in TABLES}
    had = {t: docs(B, t) if t in B.tables() else [] for t in TABLES}
    ok(
        f"five tables arrive in an empty deployment as they were, with their ids and times ({time.time() - began:.1f} s)",
        good and want == had,
        (text, {t: (len(want[t]), len(had[t])) for t in TABLES}),
    )
    ok("so every link leads to its document", links(B) == links(A) > 0, (links(A), links(B)))
    ok("and nobody is told of new ids", "new ones" not in str(person.seen[-1]), person.seen[-1])

    # The same project on both sides. Its tables are there and empty, with numbers that belong to others here.
    B.drop(B.tables())
    B.push(*convex_lab.project())
    time.sleep(2.1)
    first, before = numbers(A), numbers(B)
    twisted = sorted(t for t, n in before.items() if any(n == first.get(o) for o in TABLES if o != t))
    good, text = agent.tool("copy_tables", connection="first", tables="customers, orders, products, everything", to="second", reason="check")
    had = {t: docs(B, t) for t in TABLES[:3]}
    ok(
        f"the empty tables of a project take the ids as well, also where numbers cross ({len(twisted)} did)",
        good and all(had[t] == want[t] for t in had) and links(B) == links(A),
        (text, before, first),
    )
    ok(
        "and they keep their schema and their indexes",
        B.system("frontend/getSchemas", {"componentId": None}) == A.system("frontend/getSchemas", {"componentId": None})
        and len(B.page("customers", 5, index={"name": "by_city", "clauses": []})["page"]) == 5,
    )

    # Orders alone, into the same project with nothing in it. Their customers and products come later, or never.
    for t in B.tables():
        clear(B, t)
    time.sleep(2.1)
    good, text = agent.tool("copy_table", connection="first", table="orders", to="second", reason="check")
    ok("a table goes before the ones that it links to", good and docs(B, "orders") == want["orders"], text)
    good, text = agent.tool("copy_tables", connection="first", tables="products, customers", to="second", reason="check")
    ok("and they fit when they follow", good and links(B) == links(A) and docs(B, "products") == want["products"], text)
    # Links to documents of another kind than the ones that are there.
    B.push(*convex_lab.project([], False))
    B.drop(B.tables())
    B.add("bql_first", [{"a": 1.0}])
    B.push(*convex_lab.project())
    B.add("customers", [{k: v for k, v in x.items() if k[0] != "_"} for x in allof(A, "customers")[:3]])
    time.sleep(2.1)
    good, text = agent.tool("copy_table", connection="first", table="orders", to="second", reason="check")
    same = numbers(A)["customers"] == numbers(B)["customers"]
    ok(
        "links that would lead nowhere are told row by row, and nothing goes in",
        same or (not good and "another deployment" in text and "customer" in text and not allof(B, "orders")),
        (good, text),
    )
    if same:
        print("     (the numbers happen to be the same this time)")
    clear(B, "customers")
    time.sleep(2.1)
    good, text = agent.tool("copy_tables", connection="first", tables="customers, orders, products", to="second", reason="check")
    ok("and they go in once that table is empty", good and links(B) == links(A), text)

    # Again, onto documents that are there.
    good, text = agent.tool("copy_table", connection="first", table="products", to="second", into="products", reason="check")
    asked = str(person.seen[-1])
    now = allof(B, "products")
    ok(
        "a table with documents gets them once more, with new ids, and says so before",
        good
        and "get new ids" in asked
        and len(now) == 2 * len(want["products"]) == 2 * len({d["_id"] for d in now} & {json.loads(d)["_id"] for d in want["products"]}),
        (good, text, asked),
    )

    # A table with documents has the number that these ids belong to.
    clash = next(o for o, n in numbers(B).items() if n == first["customers"])
    good, text = agent.tool("copy_table", connection="first", table="customers", to="second", into="bql_made", reason="check")
    ok(
        f"beside {clash}, whose ids are of the same kind, a copy gets new ones",
        good and "get new ids" in str(person.seen[-1]) and len(allof(B, "bql_made")) == len(want["customers"]) and docs(B, "customers") == want["customers"],
        (text, person.seen[-1]),
    )
    B.drop(["bql_made"])
    good, text = agent.tool("copy_tables", connection="first", tables="customers, loose", to="second", reason="check")
    ok("a copy of several tables says which of them get new ids", good and "ids and times of customers" in str(person.seen[-1]), (text, person.seen[-1]))

    # The way over a file.
    clear(B, "products")
    # What others change is seen after two seconds at the latest.
    time.sleep(2.1)
    good, text = agent.tool("export_rows", connection="first", sql="select * from products", format="json", name="products")
    path = next(iter(re.findall(r"/\S+\.json", text)), "")
    if good and os.path.exists(path):
        good, text = agent.tool("import_file", connection="second", file=path, table="products", reason="check")
        ok(
            "a file of one deployment brings its documents into the other one with their ids",
            good and docs(B, "products") == want["products"],
            (text, len(docs(B, "products"))),
        )
    else:
        ok("a table goes into a file", False, text)
    for t in ("bql_made",):
        if t in B.tables():
            B.drop([t])
    print(bad, "wrong")
    sys.exit(bad > 0)


main()

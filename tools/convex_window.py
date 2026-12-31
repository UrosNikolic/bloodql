"""What a person does with Convex in the window. `tools/convex.py` runs it as the check `window`, on the deployment that
is only for tests. It needs sway, as `bin/measure` does, and a program that is built.

With names after the command only those run, such as `python3 tools/convex_window.py uses`."""

import json
import os
import re
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager

import convex_lab
import measure

URL, KEY = os.environ.get("BLOODQL_CONVEX", ""), os.environ.get("BLOODQL_CONVEX_KEY", "")
CLOUD = ".convex.cloud" in URL
SLOW = 25 if CLOUD else 12


def told(scenario, name, passed, saw=None):
    """No answer may ever show the key."""
    measure.confirm(scenario, name, passed, saw if not isinstance(saw, str) else saw.replace(KEY, "KEY"))


class Window:
    """The app on a screen of its own, with the test deployment open."""

    def __init__(self, display, hands):
        self.display, self.h = display, hands

    def keys(self, *words, wait=0.35):
        subprocess.run(["wtype", "-s", "120", *words], env=self.display.env, check=True)
        time.sleep(wait)

    def ctrl(self, key, wait=0.5):
        self.keys("-M", "ctrl", "-k", key, "-m", "ctrl", wait=wait)

    def types(self, text, wait=0.4):
        self.keys("--", text, wait=wait)

    def paste(self, text):
        subprocess.run(["wl-copy", "--", text], env=self.display.env, check=True)
        self.ctrl("v")

    def named(self, start, nth=0):
        found = [n for n in self.h.tree() if n["name"].startswith(start) and n["box"]]
        return found[nth]["box"] if len(found) > nth else None

    def click(self, start, nth=0, right=False):
        if not self.h.until(lambda: self.named(start, nth), 8):
            return False
        x, y, w, h = self.named(start, nth)
        self.h.mouse.click(int(x + min(w / 2, 40)), int(y + h / 2), 0x111 if right else 0x110)
        time.sleep(0.4)
        return True

    def cell(self, text, nth=0):
        """A cell in the rows, which are right of the list and below the head. The chosen one also says where it is."""
        found = [
            n["box"] for n in self.h.tree() if (n["name"] == text or n["name"].startswith(text + ", ")) and n["box"] and n["box"][0] > 310 and n["box"][1] > 120
        ]
        return found[nth] if len(found) > nth else None

    def choose(self, *path):
        """Presses the lines of a menu that is open."""
        return all(self.click(name) for name in path)

    def has(self, *names):
        """Which of these are buttons right now."""
        there = {n["name"] for n in self.h.tree() if n["role"] == "button"}
        return [name for name in names if any(one == name or one.startswith(name + ",") for one in there)]

    def page(self, name, sign):
        self.h.press(name, True)
        return self.h.sees(sign, SLOW)

    def query(self, text, wait=0.0, every=False):
        self.ctrl("a", 0.1)
        self.keys("-k", "BackSpace", wait=0.1)
        self.paste(text)
        self.keys("-k", "Escape", wait=0.1)
        if every:
            self.keys("-M", "ctrl", "-M", "shift", "-k", "Return", "-m", "shift", "-m", "ctrl", wait=wait)
        else:
            self.ctrl("Return", wait)


@contextmanager
def window(more="", key=KEY, size=None):
    with tempfile.TemporaryDirectory(prefix="bloodql-cw") as folder:
        display = measure.Display(folder)
        hands = None
        try:
            hands = measure.Hands(display, measure.Mouse(display), "")
            hands.engine = "convex"
            # The key goes through the environment and never into a file.
            display.env["BLOODQL_WINDOW_KEY"] = key
            with open(os.path.join(folder, "tools", "secret-tool"), "w") as f:
                f.write("#!/bin/sh\nexit 1\n")
            with open(os.path.join(hands.home, "connections.toml"), "w") as f:
                f.write(
                    f'[[connection]]\nid = "convex"\nname = "Hands"\nengine = "convex"\nhost = "{URL}"\npassword_from = "printenv BLOODQL_WINDOW_KEY"\nlabel = "local"\nchanges = "ask"\n{more}'
                )
            if size:
                display.resize(*size)
            with measure.Run(display, "--empty"):
                time.sleep(1.2)
                hands.press("Hands")
                hands.sees("customers, ", SLOW)
                yield Window(display, hands)
        finally:
            hands and hands.close()
            display.close()


def everything(lab, table):
    out, cursor = [], None
    while True:
        got = lab.page(table, 1000, cursor)
        out += got["page"]
        if got["isDone"]:
            return out
        cursor = got["continueCursor"]


def new_documents(lab):
    """CONVEX-37"""
    with window() as w:
        h, many = w.h, len(everything(lab, "customers"))

        def add(name):
            h.press("Add row", True)
            h.sees("needed", 6)
            # The new row begins at its first field, which is the address.
            for right, value in ((2, f"{name}@example.com"), (1, name), (2, "true")):
                for _ in range(right):
                    w.keys("-k", "Right", wait=0.15)
                w.keys("-k", "Return", wait=0.2)
                w.types(value, 0.2)
                w.keys("-k", "Return", wait=0.2)
            w.ctrl("s", 0.7)

        h.press("customers")
        h.sees(f"{many} rows", SLOW)
        w.keys("-k", "Next")
        w.keys("-k", "Next")
        add("Windowfirst")
        review = h.words()
        h.look("new-review")
        told("CONVEX-37", "The review lists what is saved", "new row | email Windowfirst@example.com, name Windowfirst, vip true" in review, review[-500:])
        h.press("Save", True)
        top = h.until(lambda: (w.cell("Windowfirst") or [0, 9999])[1] < 180, SLOW)
        h.look("new-saved")
        told("CONVEX-37", "The list goes to its top, where the new document is", top and h.sees(f"{many + 1} rows", SLOW), h.words()[-700:])
        told("CONVEX-37", "Convex has it", sum(d["name"] == "Windowfirst" for d in everything(lab, "customers")) == 1)

        # Sorted by the name, going up. The new one is somewhere behind.
        # The sidebar may show a field of this name as well, so it is the one above the rows.
        x, y, wide, high = next(n["box"] for n in h.tree() if n["name"].startswith("name") and n["box"] and n["box"][0] > 310 and 100 < n["box"][1] < 140)
        h.mouse.click(int(x + 20), int(y + high / 2))
        h.until(lambda: not w.cell("Windowfirst"), SLOW)
        # The sorted rows may still be on their way, and would begin at their top.
        h.until(lambda: "1 to " in h.words().split("Last page")[-1] and "Loading" not in h.words(), SLOW)
        time.sleep(0.5)
        w.keys("-k", "Next")
        add("Windowsecond")
        h.press("Save", True)
        saved = h.sees(f"{many + 2} rows", SLOW)
        time.sleep(1)
        told("CONVEX-37", "A sorted list stays where it was", saved and "1 to " not in h.words().split("Last page")[-1], h.words()[-300:])


def variables(lab):
    """CONVEX-34"""
    secret = "-----BEGIN KEY-----\nabc def\n\tlast\n-----END KEY-----"

    def value():
        return next((v["value"] for v in json.loads(lab.send("GET", "/api/v1/environment_variables")[1])["items"] if v["name"] == "WINDOW_KEY"), None)

    with window() as w:
        h = w.h
        h.press("Server", True)
        w.page("Variables", "New variable")
        h.press("New variable", True)
        h.sees("Can be read")
        w.types("WINDOW_KEY")
        w.keys("-k", "Tab")
        w.types("first")
        w.keys("-k", "Tab", wait=0.2)
        w.keys("-M", "shift", "-k", "Tab", "-m", "shift", wait=0.2)
        field = next((n for n in h.tree() if n["name"] == "Value" and n.get("text")), None)
        told("KEYS-06", "Tab goes into the value and comes back to it", field is not None and field["text"] == "first", field)
        w.ctrl("a", 0.1)
        w.paste(secret)
        h.look("variable-new")
        h.press("Add", True)
        there = h.until(lambda: value() == secret, SLOW)
        told("CONVEX-34", "A pasted key keeps its lines", there, value())
        # A new variable stays open beside the list.
        h.until(lambda: w.has("Change"), SLOW)
        h.press("Change", True)
        time.sleep(0.6)
        w.ctrl("End", 0.2)
        w.keys("-M", "shift", "-k", "Return", "-m", "shift", wait=0.2)
        w.types("more")
        h.look("variable-change")
        w.keys("-k", "Return")
        there = h.until(lambda: value() == secret + "\nmore", SLOW)
        told("CONVEX-34", "Shift Return makes a line and Return sets the value", there, value())
        time.sleep(0.8)
        h.press("Change", True)
        time.sleep(0.6)
        w.types("lost")
        w.keys("-k", "Escape", wait=0.5)
        first = h.words()
        h.look("variable-escape")
        w.keys("-k", "Escape", wait=0.5)
        told(
            "CONVEX-34",
            "The first Escape says what would be lost, the second one drops it",
            "What you typed is not kept yet" in first
            and "What you typed is not kept yet" not in h.words()
            and "New value for" not in h.words()
            and value() == secret + "\nmore",
            first[-400:],
        )


ACTS = {
    "Variables": ("New variable", ["New variable"]),
    "Backups": ("Backups", ["New backup"]),
    "Deployment": ("Deployment", ["Pause", "Resume"]),
}


def only_reading(lab):
    """CONVEX-43"""
    reader = os.environ.get("BLOODQL_CONVEX_READER", "")
    if not reader:
        print("without a key that only reads, CONVEX-43 is left out")
        return
    lab.send("PATCH", "/api/v1/environment_variables", {"changes": [{"name": "WINDOW_SHOP", "value": "Roastery"}]})
    seen = {}
    for who, key in (("reads", reader), ("full", KEY)):
        with window(key=key) as w:
            h = w.h
            h.press("Server", True)
            time.sleep(1.5)
            got = seen[who] = []
            for page, names in (("Variables", ["New variable"]), ("Backups", ["New backup"]), ("Deployment", ["Pause"])):
                h.press(page, True)
                h.until(lambda: "Refresh" in h.words(), SLOW)
                if who == "full":
                    h.until(lambda: w.has(*names), SLOW)
                else:
                    time.sleep(1.2)
                got += w.has(*names)
                h.look(f"{who}-{page}")
                if page == "Variables" and h.sees("WINDOW_SHOP", SLOW) and w.click("WINDOW_SHOP, "):
                    time.sleep(0.5)
                    got += w.has("Change", "Remove", "Show", "Copy")
                    h.look(f"{who}-variable")
    told(
        "CONVEX-43",
        "A key that only reads gets nothing that changes",
        not {"New variable", "New backup", "Pause", "Change", "Remove"} & set(seen["reads"]),
        seen["reads"],
    )
    told("CONVEX-43", "What only looks stays", {"Show"} <= set(seen["reads"]), seen["reads"])
    told("CONVEX-43", "The full key gets all of it", {"New variable", "Pause", "Change", "Remove"} <= set(seen["full"]), seen["full"])


STEPS = "one after another"


def in_steps(lab):
    """CONVEX-45"""
    with window() as w:
        h = w.h
        h.press("products")
        h.sees("Product 39", SLOW)

        def rename(*names):
            for old, new in names:
                box = w.cell(old)
                if box:
                    h.type_at(box[0] + 20, box[1] + 8, new)
            w.ctrl("s", 0.7)
            said = h.words()
            w.keys("-k", "Escape", wait=0.4)
            return said

        different = rename(("Product 39", "Alpha"), ("Product 38", "Beta"), ("Product 37", "Gamma"))
        told("CONVEX-45", "Different changes are said to go one after another", STEPS in different, different[-400:])
        same = rename(("Alpha", "Same"), ("Beta", "Same"), ("Gamma", "Same"))
        told("CONVEX-45", "The same change on several documents is one step", "Save 3 edits" in same and STEPS not in same, same[-400:])
        h.press("Review")
        time.sleep(0.6)
        h.press("Undo all")
        time.sleep(0.6)
        h.press("Queries", True)
        time.sleep(1)
        w.query("update products set price = 1 where name = 'Product 1';\nupdate products set price = 2 where name = 'Product 2'", 2, every=True)
        h.until(lambda: "Run these 2 statements?" in h.words(), SLOW)
        two = h.words()
        h.look("steps-editor")
        w.keys("-k", "Escape", wait=0.5)
        told("CONVEX-45", "Two changes in the editor say it, too", "stay" in two, two[-500:])
        w.query("update products set price = 1 where name = 'Product 1'", 2)
        h.until(lambda: "Run this change" in h.words(), SLOW)
        one = h.words()
        w.keys("-k", "Escape", wait=0.5)
        told("CONVEX-45", "One update does not", "Run this change" in one and "stay" not in one, one[-500:])


def diagram(lab):
    """MAP-45"""
    with window() as w:
        h = w.h
        h.press("Schema", True)
        h.sees("Diagram, ", SLOW)
        time.sleep(1)
        drawn = next((n["name"] for n in h.tree() if n["name"].startswith("Diagram, ")), "")
        # Six of the project and two of its component. `products.photo` points at a file, so `_storage` is there as well.
        own = len(lab.tables()) + 2
        told("MAP-45", "It starts with the tables of the project and the ones they are linked to", drawn == f"Diagram, {own + 1} tables", drawn)
        words = h.words().split("Diagram, ")[-1]
        told("MAP-45", "The scheduled functions are not drawn", "_scheduled_functions" not in words and "_storage" in words, words[:500])
        w.click("Draw _scheduled_functions")
        time.sleep(0.8)
        h.look("diagram-ticked")
        words = h.words().split("Diagram, ")[-1]
        told("MAP-45", "Ticking them puts them on screen", "_scheduled_functions" in words, words[:500])


def uses(lab):
    """SWEEP-10"""
    orders = everything(lab, "orders")
    buyers = [o["customer"] for o in orders]
    newest = everything(lab, "customers")[-1]["_id"]
    with window() as w:
        h = w.h

        def find(table, cell):
            h.press(f"{table}, {len(everything(lab, table))}")
            h.until(lambda: w.cell(cell), SLOW)
            box = w.cell(cell)
            h.mouse.click(int(box[0] + 20), int(box[1] + 8), 0x111)
            time.sleep(0.5)
            w.choose("Find where it is used")
            h.sees("Reads ", 6)
            title = h.words()
            w.keys("-k", "Return")
            h.until(lambda: " in " in h.words() and "tables." in h.words() or "Nothing" in h.words(), SLOW * 2)
            time.sleep(0.4)
            return title, h.words()

        title, said = find("customers", newest)
        many = buyers.count(newest)
        h.look("uses-customer")
        rows = said.count("| orders, customer, ")
        told("SWEEP-10", "The title says what is looked for", "Find where it is used" in title and re.search(r"Reads \d+ tables, about", title), title[-300:])
        told(
            "SWEEP-10",
            "Every document that points at it is listed, and not the document itself",
            rows == many and "| customers, _id" not in said,
            f"{rows} of {many}: {said[-500:]}",
        )
        if many:
            w.click("orders, customer, ")
            alone = h.sees(f"{many} row", SLOW)
            told("SWEEP-10", "A match opens its table with only those rows", alone, h.words()[-500:])
        product = everything(lab, "products")[-1]["_id"]
        # The sales of `events` keep the ids of products as well, inside a list of objects.
        inside = sum(product in o["products"] for o in orders) + sum(product in json.dumps(e) for e in everything(lab, "events"))
        _, said = find("products", product)
        h.look("uses-product")
        found = re.search(r"([\d,]+) match(?:es)? in \d+ tables?\.", said)
        rows = int(found[1].replace(",", "")) if found else 0
        told("SWEEP-10", "Ids inside a list are found, too", rows == inside and "| orders, products, " in said, f"{rows} of {inside}: {said[-500:]}")


def onto_itself(lab):
    """MOVE-09"""
    for more, named in (
        ("", None),
        ('[[connection]]\nid = "lite"\nname = "Paper"\nengine = "sqlite"\nlabel = "local"\nchanges = "ask"\nfile = "FILE"\n', "Paper"),
    ):
        with tempfile.TemporaryDirectory(prefix="bloodql-paper") as folder:
            path = os.path.join(folder, "paper.db")
            subprocess.run([sys.executable, "-c", "import sqlite3, sys; sqlite3.connect(sys.argv[1]).execute('create table a (b)')", path], check=True)
            with window(more.replace("FILE", path)) as w:
                h = w.h
                h.press("Add", False)
                time.sleep(0.5)
                w.choose("Copy tables")
                time.sleep(1.2)
                said = h.words()
                h.look(f"onto-itself-{named}")
                if named:
                    told("MOVE-09", "The other database is chosen", "Paper" in said and "Copy" in said, said[-500:])
                else:
                    told(
                        "MOVE-09",
                        "Without another database a message says so and adds one",
                        "no other database" in said and "Add a database" in said,
                        said[-500:],
                    )


CHECKS = {
    "documents": new_documents,
    "variables": variables,
    "reading": only_reading,
    "steps": in_steps,
    "diagram": diagram,
    "uses": uses,
    "itself": onto_itself,
}


def run(name):
    """One check with a try of its own. One that broke off has failed."""
    try:
        return measure.attempt(lambda: CHECKS[name](convex_lab.Convex(URL, KEY)))
    except Exception as e:
        said = f"{type(e).__name__}: {e}".replace(KEY, "KEY")
        print(f"FAIL  {name} broke off, {said[:400]}", flush=True)
        return [{"state": "FAIL"}]


def main():
    only = sys.argv[1:] or list(CHECKS)
    done = []
    try:
        # What only looks goes first and side by side, since the others change the documents it counts.
        for some in (("reading", "diagram", "uses", "itself"), ("documents", "variables", "steps")):
            with ThreadPoolExecutor(4) as pool:
                done += [r for all in pool.map(run, [name for name in some if name in only]) for r in all]
    finally:
        convex_lab.Convex(URL, KEY).send("PATCH", "/api/v1/environment_variables", {"changes": [{"name": name, "value": None} for name in ("WINDOW_KEY", "WINDOW_SHOP")]})
    return 0 if done and all(r["state"] == "pass" for r in done) else 1


if __name__ == "__main__":
    sys.exit(main())

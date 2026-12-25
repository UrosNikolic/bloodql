"""Uses the app like somebody in a hurry, at random. It must never end by itself.

    python3 tools/monkey.py [SECONDS] [SEED…]

Every seed does the same things again. The app runs without a network, without a home folder and without the desktop, so nothing
it is made to click can reach anything of the person who runs this."""

import concurrent.futures
import os
import random
import sqlite3
import subprocess
import sys
import tempfile
import time

import measure

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEXTS = ["select 1", "select * from people where name like 'A%'\norder by na", "select p.name, count(*) from people p\njoin orders o on o.person_id = p.id\ngroup by 1",
         "-- žuta kafa ☕\nselect 'ünïcode' as \"naïve\"", "sel", "from ", " where id > :least", "\n\n", "update people set name = 'x' where id = 1", "(", "'", "42", "Å", "drop"]
KEYS = ["Return", "Escape", "Tab", "Down", "Up", "Left", "Right", "Home", "End", "BackSpace", "Delete", "Page_Down", "Page_Up", "F2", "F5", "slash", "space"]
HELD = ["1", "2", "3", "4", "5", "6", "t", "w", "Tab", "Return", "b", "z", "a", "f", "k", "s", "d", "c", "v", "x", "comma", "slash", "e", "p", "i", "j", "l", "g", "Down", "Up", "Left", "Right", "End", "Home", "plus", "minus", "0"]


def database(path):
    with sqlite3.connect(path) as db:
        db.execute("create table people (id integer primary key, name text, about text, born date)")
        db.execute("create table orders (id integer primary key, person_id integer references people, total real, raw blob)")
        db.execute("create view rich as select * from orders where total > 100")
        db.execute('create table "odd "" žuto" (a, b)')
        db.executemany("insert into people (name, about, born) values (?, ?, ?)", [(f"Person {i}", None if i % 7 == 0 else "ž☕\n" * (i % 5), "2020-01-01") for i in range(1500)])
        db.executemany("insert into orders (person_id, total, raw) values (?, ?, ?)", [(1 + i % 1500, i * 1.5, bytes([i % 256] * (i % 9))) for i in range(4000)])


def one(seed, seconds):
    dice = random.Random(seed)
    did = []
    with tempfile.TemporaryDirectory(prefix="bloodql-monkey") as folder:
        display = measure.Display(folder)
        mouse = measure.Mouse(display)
        home = display.env["BLOODQL_HOME"]
        os.makedirs(home, exist_ok=True)
        os.makedirs(f"{folder}/person")
        for name in ("one", "two"):
            database(f"{folder}/{name}.db")
        with open(f"{home}/connections.toml", "w") as f:
            for name, label in (("one", "local"), ("two", "staging")):
                f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "sqlite"\nlabel = "{label}"\nchanges = "{"allow" if name == "one" else "ask"}"\nfile = "{folder}/{name}.db"\n\n')
        with open(f"{home}/settings.toml", "w") as f:
            f.write('updates = "off"\n' + ("vim = true\n" if seed % 3 == 0 else "") + ('theme = "light"\n' if seed % 2 else ""))
        closed = ["bwrap", "--ro-bind", "/", "/", "--dev-bind", "/dev", "/dev", "--proc", "/proc", "--tmpfs", "/home", "--tmpfs", "/root", "--tmpfs", "/run", "--tmpfs", "/tmp", "--bind", folder, folder, "--ro-bind", ROOT, ROOT,
                  "--unshare-net", "--unshare-pid", "--die-with-parent", "--setenv", "HOME", f"{folder}/person", "--unsetenv", "SSH_AUTH_SOCK"]
        words = open(f"{folder}/words", "w")

        def start():
            app = subprocess.Popen([*closed, os.path.join(ROOT, "build", "bloodql")], env=display.env, stderr=words, stdout=words)
            time.sleep(1.2)
            return app

        def tap(*keys):
            subprocess.run(["wtype", "-s", "20", *keys], env=display.env, capture_output=True)

        size = list(display.size)
        app = start()
        mouse.click(size[0] // 2, 490)
        time.sleep(0.5)
        until = time.time() + seconds
        starts = 0
        try:
            while time.time() < until:
                what = dice.choices(["click", "right", "drag", "wheel", "key", "ctrl", "shift", "text", "size", "window", "pause"], [30, 6, 7, 6, 14, 22, 6, 10, 1, 1, 3])[0]
                x, y = dice.randrange(2, size[0]), dice.choice([dice.randrange(size[1]), dice.randrange(60), dice.randrange(size[1])])
                key = ""
                if what == "click":
                    mouse.click(x, y)
                    if dice.random() < 0.15:
                        mouse.click(x, y)
                elif what == "right":
                    mouse.click(x, y, 0x111)
                elif what == "drag":
                    mouse.move(x, y)
                    mouse.button(1)
                    to = (dice.randrange(size[0]), dice.randrange(size[1]))
                    for i in range(1, 9):
                        mouse.move(x + (to[0] - x) * i // 8, y + (to[1] - y) * i // 8)
                        time.sleep(0.01)
                    mouse.button(0)
                    key = to
                elif what == "wheel":
                    mouse.move(x, y)
                    key = dice.choice([-900, -120, 120, 900])
                    mouse.wheel(key)
                elif what == "key":
                    key = dice.choice(KEYS)
                    tap("-k", key)
                elif what in ("ctrl", "shift"):
                    key = dice.choice(HELD)
                    more = ["-M", "shift"] if what == "shift" else []
                    tap("-M", "ctrl", *more, "-k", key, *(["-m", "shift"] if more else []), "-m", "ctrl")
                elif what == "text":
                    key = dice.choice(TEXTS)
                    tap("--", key)
                elif what == "size":
                    size = list(dice.choice([(1440, 900), (900, 520), (2000, 700), (1100, 1300)]))
                    display.resize(*size)
                elif what == "window":
                    tap("-M", "ctrl", "-M", "shift", "-k", "n", "-m", "shift", "-m", "ctrl")
                did.append((what, x, y, key))
                time.sleep(dice.choice([0.01, 0.03, 0.03, 0.12]))
                if app.poll() is not None:
                    if app.returncode != 0:
                        break
                    # It may have been told to close. Then it comes back with what it wrote down.
                    starts += 1
                    app = start()
            code = app.poll()
            if os.environ.get("BLOODQL_PICTURES"):
                subprocess.run(["grim", os.path.join(os.environ["BLOODQL_PICTURES"], f"monkey-{seed}.png")], env=display.env)
        finally:
            if app.poll() is None:
                app.terminate()
            app.wait()
            display.close()
        words.close()
        with open(f"{folder}/words") as f:
            said = f.read()
        return seed, code, starts, did, said


def main():
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 45
    seeds = [int(x) for x in sys.argv[2:]] or list(range(1, 9))
    bad = 0
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        for seed, code, starts, did, said in pool.map(lambda s: one(s, seconds), seeds):
            fine = code in (None, 0) and "trap" not in said
            bad += not fine
            print(f"MONKEY-01 {'pass' if fine else 'FAIL'} The app goes on after everything seed {seed} does: {len(did)} things done, started again {starts} times")
            if not fine:
                print(f"  it ended with {code}\n  " + "\n  ".join(said.strip().split("\n")[:3]))
                for one_thing in did[-14:]:
                    print("   ", *one_thing)
    sys.exit(bad > 0)


if __name__ == "__main__":
    main()

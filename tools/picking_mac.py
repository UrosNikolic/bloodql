"""Picks files in the real window of a Mac, pressing buttons by the names BloodQL gives them. `tools/picking_mac.py`

Run by GitHub, since it needs a Mac. Pictures of every step are kept in build/pictures."""
import os
import sqlite3
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
APP = os.path.join(ROOT, "build", "BloodQL.app")
PICTURES = os.path.join(ROOT, "build", "pictures")
HANDS = os.path.join(ROOT, "build", "hands_mac")
failed = 0


def check(scenario, title, good, about=""):
    global failed
    failed += not good
    print(f"{scenario} {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}", flush=True)


def hands(what, *words):
    """What tools/hands_mac.c says about the running app."""
    app = subprocess.run(["pgrep", "-x", "BloodQL"], capture_output=True, text=True).stdout.split()
    if not app:
        return 1, "", "BloodQL is not running"
    done = subprocess.run([HANDS, what, app[0], *words], capture_output=True, text=True, timeout=60)
    return done.returncode, done.stdout, done.stderr.strip()


def parts():
    return [line.split("\t", 2) for line in hands("tree")[1].splitlines() if line.count("\t") >= 2]


def sees(text, seconds=10):
    return until(lambda: any(text in part for line in parts() for part in line), seconds)


def until(what, seconds=10):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if what():
            return True
        time.sleep(0.3)
    return False


def press(name):
    for _ in range(12):
        code, _, said = hands("press", name)
        if code == 0:
            time.sleep(0.6)
            return True
        time.sleep(0.4)
    print(f"could not press {name}: {said}", flush=True)
    return False


def keys(line):
    done = subprocess.run(["osascript", "-e", f'tell application "System Events" to {line}'], capture_output=True, text=True, timeout=60)
    if done.returncode:
        print(f"no keys: {done.stderr.strip()}", flush=True)
    time.sleep(0.7)


def what_is_there():
    return "; ".join(" = ".join(x for x in part[1:] if x) for part in parts() if any(part[1:]))[:1400]


def picture(name):
    subprocess.run(["screencapture", "-x", f"{PICTURES}/{name}.png"], capture_output=True)


def panel():
    """Whether the window of the Mac is open. It is a window of its own, beside the one of BloodQL."""
    return any(role == "AXWindow" and name != "BloodQL" for role, name, _ in parts())


def pick(path):
    """Types a path the way a person does on a Mac, with Command Shift G."""
    subprocess.run(["pbcopy"], input=path, text=True, env={**os.environ, "LANG": "en_US.UTF-8"}, check=True)
    keys('keystroke "g" using {command down, shift down}')
    keys('keystroke "a" using {command down}')
    keys('keystroke "v" using {command down}')
    keys("key code 36")
    time.sleep(1)
    # The file is chosen now, and its button is pressed like any other.
    return press("Open") and until(lambda: not panel())


def main():
    os.makedirs(PICTURES, exist_ok=True)
    subprocess.run(["clang", "-Wall", "-Wextra", os.path.join(ROOT, "tools", "hands_mac.c"), "-framework", "ApplicationServices", "-o", HANDS], check=True)
    with tempfile.TemporaryDirectory(prefix="bloodql-pick") as folder:
        folder = os.path.realpath(folder)
        place = f"{folder}/shop é"
        os.makedirs(place)
        os.makedirs(f"{folder}/home")
        for name, word in (("shop.db", "first"), ("no ending", "second")):
            db = sqlite3.connect(f"{place}/{name}")
            db.executescript(f"create table notes (id integer primary key, body text); insert into notes values (1, '{word}');")
            db.close()
        with open(f"{place}/letter.txt", "w") as f:
            f.write("Not a database, and long enough to look at.\n")
        subprocess.run(["open", "-n", "--env", f"BLOODQL_HOME={folder}/home", "--env", "BLOODQL_UPDATES=http://127.0.0.1:9", APP], check=True)
        try:
            walk(folder, place)
        finally:
            subprocess.run(["pkill", "-x", "BloodQL"])


def kept(folder):
    for at, _, files in os.walk(f"{folder}/home"):
        if "connections.toml" in files:
            with open(f"{at}/connections.toml") as f:
                return f.read()
    return ""


def walk(folder, place):
    until(lambda: len(parts()) > 8, 20)
    print("\n".join(" | ".join(p) for p in parts()[:80]), hands("tree")[2], flush=True)
    keys('set frontmost of process "BloodQL" to true')
    press("Add a database")
    press("Open a file")
    opened = until(panel, 20)
    picture("picking-open")
    check("CONN-41", "Open a file opens the window of the Mac", opened, what_is_there())
    if not opened:
        return
    keys("key code 53")
    check("CONN-41", "Leaving it changes nothing", until(lambda: not panel()) and sees("Paste a database link"), what_is_there())

    press("Open a file")
    until(panel)
    check("CONN-41", "A chosen database opens", pick(f"{place}/shop.db") and sees("first"), what_is_there())
    picture("picking-opened")

    press("shop, Local")
    press("Add a database")
    press("Open a file")
    until(panel)
    check("CONN-41", "A letter is refused by its name", pick(f"{place}/letter.txt") and sees("letter.txt is no SQLite or DuckDB file"), what_is_there())
    picture("picking-refused")

    press("Set up by hand")
    press("SQLite")
    press("Choose a file")
    until(panel)
    check("CONN-41", "The button in a field puts the path there", pick(f"{place}/no ending") and sees(f"{place}/no ending"), what_is_there())
    picture("picking-field")
    press("Choose a file")
    opened = until(panel)
    press("Back")
    check("CONN-41", "The window goes with the form that asked for it", opened and until(lambda: not panel()), what_is_there())

    press("Close")
    press("Export")
    press("Choose where to save")
    opened = until(panel)
    picture("picking-save")
    press("Save")
    check("CONN-41", "The window for saving starts with the name that stands there", opened and until(lambda: not panel()) and sees(f"{folder}/home/notes.csv"), what_is_there())
    check("CONN-41", "BloodQL is still there", subprocess.run(["pgrep", "-x", "BloodQL"], capture_output=True).returncode == 0)

    press("Cancel")
    for name, word in (("no ending", "second"), ("shop.db", "first")):
        subprocess.run(["open", "-a", APP, f"{place}/{name}"], check=True)
        check("CONN-41", f"{name} opens from Finder", sees(word), what_is_there())
    picture("picking-finder")
    saved = kept(folder)
    check("CONN-41", "What was chosen is kept once", saved.count(f'file = "{place}/shop.db"') == 1 and "letter" not in saved, saved)


main()
sys.exit(1 if failed else 0)

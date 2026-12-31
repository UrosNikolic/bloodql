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
failed = 0

# Every part of the front window as a line with its role, its name and its text.
PARTS = """
tell application "System Events" to tell process "BloodQL"
    set told to ""
    repeat with w in windows
        set told to told & "window|" & (name of w as text) & "|" & linefeed
        repeat with e in (entire contents of w)
            try
                set r to role of e
                set n to ""
                try
                    set n to description of e
                end try
                try
                    if (title of e) is not missing value and (title of e) is not "" then set n to title of e
                end try
                set x to ""
                try
                    set x to value of e as text
                end try
                set told to told & r & "|" & n & "|" & x & linefeed
            end try
        end repeat
    end repeat
    return told
end tell
"""
PRESS = """
on run argv
    tell application "System Events" to tell process "BloodQL"
        repeat with w in windows
            repeat with e in (entire contents of w)
                try
                    set n to description of e
                    try
                        if (title of e) is not missing value and (title of e) is not "" then set n to title of e
                    end try
                    if n is (item 1 of argv) and role of e is not "AXStaticText" then
                        perform action "AXPress" of e
                        return "pressed"
                    end if
                end try
            end repeat
        end repeat
        return "nothing has that name"
    end tell
end run
"""


def check(scenario, title, good, about=""):
    global failed
    failed += not good
    print(f"{scenario} {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}", flush=True)


def script(text, *words):
    done = subprocess.run(["osascript", "-", *words], input=text, capture_output=True, text=True, timeout=60)
    return done.stdout.strip() if done.returncode == 0 else f"refused: {done.stderr.strip()}"


def parts():
    return [line.split("|", 2) for line in script(PARTS).splitlines() if line.count("|") >= 2]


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
    said = ""
    for _ in range(12):
        said = script(PRESS, name)
        if said == "pressed":
            time.sleep(0.6)
            return True
        time.sleep(0.4)
    print(f"could not press {name}: {said}", flush=True)
    return False


def keys(line):
    said = script(f'tell application "System Events" to {line}')
    if said.startswith("refused"):
        print(said, flush=True)
    time.sleep(0.7)


def picture(name):
    subprocess.run(["screencapture", "-x", f"{PICTURES}/{name}.png"], capture_output=True)


def panel():
    """Whether the window of the Mac is open. Its Cancel is the only one there is."""
    return any(role == "AXButton" and name == "Cancel" for role, name, _ in parts())


def pick(path):
    """Types a path the way a person does on a Mac, with Command Shift G."""
    subprocess.run(["pbcopy"], input=path, text=True, env={**os.environ, "LANG": "en_US.UTF-8"}, check=True)
    keys('keystroke "g" using {command down, shift down}')
    keys('keystroke "a" using {command down}')
    keys('keystroke "v" using {command down}')
    keys("key code 36")
    time.sleep(1)
    keys("key code 36")
    return until(lambda: not panel())


def main():
    os.makedirs(PICTURES, exist_ok=True)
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
    until(lambda: len(parts()) > 3, 20)
    print("\n".join("|".join(p) for p in parts()[:60]), flush=True)
    keys('set frontmost of process "BloodQL" to true')
    press("Add a database")
    press("Open a file")
    opened = until(panel, 20)
    picture("picking-open")
    check("CONN-41", "Open a file opens the window of the Mac", opened, parts()[:60])
    if not opened:
        return
    keys("key code 53")
    check("CONN-41", "Leaving it changes nothing", until(lambda: not panel()) and sees("Paste a database link"), parts()[:60])

    press("Open a file")
    until(panel)
    check("CONN-41", "A chosen database opens", pick(f"{place}/shop.db") and sees("first"), parts()[:60])
    picture("picking-opened")

    press("shop, Local")
    press("Add a database")
    press("Open a file")
    until(panel)
    check("CONN-41", "A letter is refused by its name", pick(f"{place}/letter.txt") and sees("letter.txt is no SQLite or DuckDB file"), parts()[:60])
    picture("picking-refused")

    press("Set up by hand")
    press("SQLite")
    press("Choose a file")
    until(panel)
    check("CONN-41", "The button in a field puts the path there", pick(f"{place}/no ending") and sees(f"{place}/no ending"), parts()[:60])
    picture("picking-field")
    press("Choose a file")
    opened = until(panel)
    press("Back")
    check("CONN-41", "The window goes with the form that asked for it", opened and until(lambda: not panel()), parts()[:60])

    press("Close")
    press("Export")
    press("Choose where to save")
    opened = until(panel)
    picture("picking-save")
    keys("key code 36")
    check("CONN-41", "The window for saving starts with the name that stands there", opened and until(lambda: not panel()) and sees("/notes.csv"), parts()[:60])
    check("CONN-41", "BloodQL is still there", subprocess.run(["pgrep", "-x", "BloodQL"], capture_output=True).returncode == 0)
    saved = kept(folder)
    check("CONN-41", "What was chosen is kept once", saved.count(f'file = "{place}/shop.db"') == 1 and "letter" not in saved, saved)


main()
sys.exit(1 if failed else 0)

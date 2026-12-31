"""Picking a file in the window of the system, with the real portal of the desktop on a bus and a screen of their own. `tools/picking.py`"""
import json, os, sqlite3, subprocess, sys, tempfile, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import measure

PORTALS = ("/usr/lib/xdg-desktop-portal-gtk", "/usr/lib/xdg-desktop-portal", "/usr/libexec/xdg-desktop-portal-gtk", "/usr/libexec/xdg-desktop-portal")
failed = 0


def check(scenario, title, good, about=""):
    global failed
    failed += not good
    print(scenario, "pass" if good else "FAIL", title + ("" if good else f": {about}"), flush=True)


def main():
    programs = [p for p in PORTALS if os.path.exists(p)]
    if len(programs) != 2:
        print("Skipped, since the desktop portal and its GTK part are not installed here.")
        return
    with tempfile.TemporaryDirectory(prefix="bloodql-pick") as folder:
        display = measure.Display(folder)
        started = []
        try:
            walk(display, folder, programs, started)
        finally:
            for one in started[::-1]:
                one.terminate()
                one.wait()
            display.close()


def walk(display, folder, programs, started):
    display.env["HOME"] = folder
    place = f"{folder}/Projects/shop é"
    os.makedirs(place)
    for name, word in (("shop.db", "first"), ("no ending", "second")):
        db = sqlite3.connect(f"{place}/{name}")
        db.executescript(f"create table notes (id integer primary key, body text); insert into notes values (1, '{word}');")
        db.close()
    with open(f"{place}/letter.txt", "w") as f:
        f.write("Not a database, and long enough to look at.\n")
    mouse = measure.Mouse(display)
    h = measure.Hands(display, mouse, "")
    ours = {**display.env, "GSETTINGS_BACKEND": "memory", "XDG_DATA_HOME": f"{folder}/data", "XDG_CACHE_HOME": f"{folder}/cache", "XDG_CONFIG_HOME": f"{folder}/config", "XDG_CURRENT_DESKTOP": "sway"}
    ours.pop("LD_LIBRARY_PATH", None)
    bus = "--address=" + display.env["DBUS_SESSION_BUS_ADDRESS"]

    def portal():
        for p in programs:
            started.append(subprocess.Popen([p], env=ours, cwd=folder, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
        return until(lambda: subprocess.run(["busctl", bus, "status", "org.freedesktop.portal.Desktop"], env=ours, capture_output=True).returncode == 0, 20)

    def until(what, seconds=10):
        end = time.time() + seconds
        while time.time() < end:
            if what():
                return True
            time.sleep(0.1)
        return bool(what())

    def window():
        """The window for picking, or nothing."""
        def all_of(n):
            yield n
            for x in n["nodes"] + n["floating_nodes"]:
                yield from all_of(x)
        tree = json.loads(subprocess.run(["swaymsg", "-t", "get_tree", "-r"], env=display.env, capture_output=True, text=True).stdout)
        return next((n for n in all_of(tree) if n.get("app_id") == "xdg-desktop-portal-gtk"), None)

    def keys(*what):
        subprocess.run(["wtype", "-s", "120", *what], env=display.env, check=True)
        time.sleep(0.4)

    def press(end):
        """Presses Cancel at the start of the title with 0, or Open at the end of it with 1."""
        for _ in range(4):
            there = window()
            if there is None:
                return True
            box = there["rect"]
            mouse.click(box["x"] + (box["width"] - 45 if end else 45), box["y"] + 22)
            if until(lambda: window() is None, 2):
                return True
        return False

    def pick(path):
        # The first letter only opens the line for a path there. Its buttons stand at both ends of the title.
        time.sleep(1)
        keys("--", "/")
        time.sleep(0.6)
        keys("-d", "15", "--", path[1:])
        return press(1)

    with measure.Run(display, "--empty") as run:
        time.sleep(1.2)
        subprocess.run(["swaymsg", 'fullscreen disable; for_window [app_id="xdg-desktop-portal-gtk"] floating enable'], env=display.env, capture_output=True)
        h.press("Add a database")
        h.press("Open a file")
        check("CONN-39", "A desktop without such a window says so, and the path can still be typed", until(lambda: h.sees("This desktop has no window for picking files"), 25), h.words()[:300])
        if not portal():
            check("CONN-39", "The portal starts", False)
            return

        h.press("Open a file")
        check("CONN-39", "Open a file opens the window of the system", until(window) and window()["name"] == "Open a database", window())
        h.look("picking-open")
        time.sleep(1)
        check("CONN-39", "Leaving it changes nothing", press(0) and h.sees("Paste a database link"), h.words()[:300])

        h.press("Open a file")
        until(window)
        check("CONN-39", "A chosen database opens", pick(f"{place}/shop.db") and h.sees("first", 10), h.words()[:300])

        h.press("shop, Local")
        h.press("Add a database")
        h.press("Open a file")
        until(window)
        check("CONN-39", "One without an ending is known by what is in it", pick(f"{place}/no ending") and h.sees("second", 10), h.words()[:300])

        h.press("no ending, Local")
        h.press("Add a database")
        h.press("Open a file")
        until(window)
        check("CONN-39", "A letter is refused by its name", pick(f"{place}/letter.txt") and h.sees("letter.txt is no SQLite or DuckDB file", 10), h.words()[:300])
        with open(f"{h.home}/connections.toml") as f:
            saved = f.read()
        check("CONN-39", "What was chosen is kept once", saved.count("shop.db\"") >= 1 and saved.count(f'file = "{place}/shop.db"') == 1 and "letter" not in saved, saved)

        # The list is still open after a refusal, so another file can be chosen.
        h.press("Set up by hand")
        h.press("SQLite")
        h.press("Choose a file")
        until(window)
        check("CONN-40", "The button in a field puts the path there", h.sees("New connection") and pick(f"{place}/shop.db") and until(lambda: any(n["name"] == "Database file" and n["text"] == f"{place}/shop.db" for n in h.tree())), h.words()[-400:])
        h.press("Choose a file")
        opened = until(window)
        # The form is left with the mouse, since the keys belong to the window on top.
        h.press("Back")
        check("CONN-40", "The window goes with the form that asked for it", opened and until(lambda: window() is None), window())

        h.press("Close") if h.sees("Paste a database link") else None
        h.press("Export")
        h.press("Choose where to save")
        until(window)
        kept = window() and window()["name"]
        time.sleep(1)
        saved = press(1) and until(lambda: any(n["name"] == "Save as" and n["text"].endswith("/notes.csv") for n in h.tree()))
        check("CONN-40", "The window for saving starts with the name that stands there", saved and kept == "Save as", (kept, [n["text"] for n in h.tree() if n["text"]]))
        check("CONN-40", "BloodQL is still there", run.alive())

        h.press("Choose where to save")
        opened = until(window)
        subprocess.run(["swaymsg", '[app_id="bloodql"] kill'], env=display.env, capture_output=True)
        check("CONN-40", "Closing BloodQL takes the window along", opened and until(lambda: run.process.poll() is not None, 5) and until(lambda: window() is None, 5), (opened, run.process.poll(), window() is None))
    h.close()


main()
sys.exit(1 if failed else 0)

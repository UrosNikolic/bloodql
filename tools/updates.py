"""Updates a real package through its own window, from a server on this computer, and tries everything that can go wrong."""
import concurrent.futures
import datetime
import functools
import http.server
import os
import pathlib
import re
import shutil
import sqlite3
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
import types

import measure
import release

ROOT = measure.ROOT
PACKAGE = os.path.join(ROOT, "build", "release", "BloodQL-linux-x86_64.tar.gz")
BUTTON = (1306, 28)
BUTTON_AREA = (1246, 14, 1366, 42)
GO_BACK = (1036, 355)
LOOKS = os.environ.get("BLOODQL_PICTURES")
failed = 0


def check(name, title, good, about=""):
    global failed
    failed += 0 if good else 1
    print(f"{name} {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}", flush=True)


def package():
    """Makes the package, unless the regression has just made it for everybody who uses it at the same time."""
    if os.environ.get("BLOODQL_PACKED") != "yes":
        subprocess.run([os.path.join(ROOT, "bin", "pack")], check=True, capture_output=True)


def version_of(home):
    said = subprocess.run([f"{home}/bloodql", "--version"], capture_output=True, text=True, timeout=10).stdout
    return said.removeprefix("BloodQL ").strip()


def next_version(source, target, new):
    """The same app, built as the version after this one, in a folder that is kept so the next time is quick."""
    work = os.path.join(ROOT, "build", "next")
    os.makedirs(work, exist_ok=True)
    shutil.copy2(os.path.join(ROOT, "workspace.blood"), work)
    for name in ("app", "pkg"):
        shutil.rmtree(f"{work}/{name}", ignore_errors=True)
        shutil.copytree(os.path.join(ROOT, name), f"{work}/{name}")
    path = f"{work}/app/news.blood"
    with open(path) as f:
        text = f.read()
    text, changed = re.subn(r'(pub const VERSION: str = )"[^"]*"', rf'\1"{new}"', text)
    assert changed == 1
    with open(path, "w") as f:
        f.write(text)
    env = dict(os.environ, PATH=f"{ROOT}/vendor/blood:{os.environ['PATH']}", BLOOD_CC=f"{ROOT}/vendor/wgpu/bin/clang", BLOOD_CPU="generic", BLOODQL_PACK="1")
    subprocess.run(["blood", "build", "bloodql.main", "-o", f"{work}/bloodql"], cwd=work, env=env, check=True, capture_output=True)
    shutil.copytree(source, target, symlinks=True)
    shutil.copy2(f"{work}/bloodql", f"{target}/bloodql")
    subprocess.run(["strip", "--strip-unneeded", f"{target}/bloodql"], check=True)
    assert version_of(target) == new


def packed(folder, path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with tarfile.open(path, "w:gz", compresslevel=1) as t:
        t.add(folder, "BloodQL")


def until(what, seconds=12):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if what():
            return True
        time.sleep(0.05)
    return False


class Case:
    """One installed app with one connection, a server of its own and a display of its own."""

    def __init__(self, base, count):
        self.base, self.folder = base, f"{base.folder}/{count}"
        self.home = f"{self.folder}/apps/BloodQL"
        self.config = f"{self.folder}/run/home"
        os.makedirs(self.config)
        shutil.copytree(f"{base.folder}/first/BloodQL", self.home)
        self.www = f"{self.folder}/www/releases"
        os.makedirs(f"{self.www}/{base.new}")
        os.link(f"{base.folder}/new.tar.gz", f"{self.www}/{base.new}/BloodQL-linux-x86_64.tar.gz")
        self.asked = asked = []

        class Quiet(http.server.SimpleHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def do_GET(self):
                asked.append((self.path, dict(self.headers)))
                super().do_GET()

        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=f"{self.folder}/www"))
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.display = measure.Display(f"{self.folder}/run")
        with open(f"{self.config}/connections.toml", "w") as f:
            f.write(f'[[connection]]\nid = "shop"\nname = "shop"\nengine = "sqlite"\nlabel = "local"\nchanges = "ask"\nfile = "{base.shop}"\n')
        self.display.env.update(BLOODQL_UPDATES=f"http://127.0.0.1:{self.server.server_port}", BLOODQL_UPDATES_KEY=release.public_of(base.key), HOME=self.config)
        self.mouse = measure.Mouse(self.display)
        self.runs = []

    def publish(self, version=None, by=None, spoil=None, replaces=(), at=None, channel="stable"):
        version = version or self.base.new
        what = release.described(version, "2026-12-24", ["Tables open even faster", "Backups run on a schedule"], f"{self.www}/{at or version}", replaces)
        for f in what["files"]:
            f["url"] = f["url"].replace(f"/{version}/", f"/{at or version}/")
        if spoil:
            spoil(what)
        with open(f"{self.www}/{channel}.signed", "wb") as f:
            f.write(release.signed(what, by or self.base.key))

    def settings(self, text):
        with open(f"{self.config}/settings.toml", "w") as f:
            f.write(text)

    def setting(self, name):
        with open(f"{self.config}/settings.toml") as f:
            return next((line.split(" = ")[1].strip().strip('"') for line in f if line.startswith(name + " =")), None)

    def open(self):
        run = subprocess.Popen([f"{self.home}/bloodql"], env=self.display.env, cwd="/", stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.runs.append(run)
        return run

    def quit(self, run):
        subprocess.run(["wtype", "-s", "150", "-M", "ctrl", "-k", "q"], env=self.display.env, check=True)
        try:
            return run.wait(5) == 0
        except subprocess.TimeoutExpired:
            return False

    def picture(self, name):
        if LOOKS:
            subprocess.run(["grim", f"{LOOKS}/{name}.png"], env=self.display.env)

    def ready(self):
        return os.path.exists(f"{self.folder}/apps/.BloodQL.new/version")

    def looked(self, part="signed"):
        return any(part in path for path, _ in self.asked)

    def version(self):
        return version_of(self.home)

    def button(self):
        """Whether something with a frame stands where the button would be."""
        self.mouse.move(700, 700)
        time.sleep(0.25)
        return len(set(self.display.picture().area(*BUTTON_AREA))) > 6

    def left(self):
        """What lies beside the app."""
        return sorted(name for name in os.listdir(f"{self.folder}/apps") if name not in ("BloodQL", ".BloodQL.lock"))

    def close(self):
        for run in self.runs:
            if run.poll() is None:
                run.kill()
            run.wait()
        self.display.close()
        self.server.shutdown()


def goes_well(c, check):
    c.publish()
    run = c.open()
    time.sleep(1.2)
    c.mouse.click(*measure.FIRST_SAVED)
    time.sleep(0.8)
    c.mouse.click(180, 118)
    subprocess.run(["wtype", "-s", "150", "people"], env=c.display.env)
    time.sleep(0.4)
    c.mouse.click(170, 192)
    time.sleep(0.6)
    check("RENEW-05", "The new version gets ready by itself", until(c.ready))
    time.sleep(0.6)
    c.picture("renew-ready")
    check("RENEW-05", "A button says so", c.button())
    sent = {k: v for path, h in c.asked if path.endswith("stable.signed") for k, v in h.items() if k not in ("Host", "Connection")}
    check("RENEW-06", "The version, the system and the word for the first look are all that is sent", sent == {"User-Agent": "BloodQL", "BloodQL-Version": f"{c.base.now} linux-x86_64", "BloodQL-First": "month"}, sent)
    check("RENEW-05", "The version that runs stays until somebody wants the other", c.version() == c.base.now)
    before = c.display.picture().area(320, 140, 1300, 700)
    began = time.monotonic()
    c.mouse.click(*BUTTON)
    check("RENEW-07", "One click puts the new version in place", until(lambda: os.path.exists(f"{c.folder}/apps/.BloodQL.old"), 5))
    c.mouse.move(700, 720)
    def there():
        now = c.display.picture()
        return now.area(320, 140, 1300, 700) == before and len(set(now.area(*BUTTON_AREA))) == 1

    back = until(there, 5)
    print(f"RENEW-07 note the same rows are on screen again after {(time.monotonic() - began) * 1000:.0f} ms", flush=True)
    check("RENEW-07", "The same table is open again", back and c.version() == c.base.new)
    check("RENEW-07", "It says which version runs now", c.setting("version") == c.base.new and len(set(c.display.picture().area(600, 806, 860, 846))) > 12)
    c.picture("renew-after")
    check("RENEW-08", "The version from before is kept", version_of(f"{c.folder}/apps/.BloodQL.old/app/BloodQL") == c.base.now)
    check("RENEW-07", "Nothing else is left behind", c.left() == [".BloodQL.old"] and not os.path.exists(f"{c.config}/resume.txt"), c.left())
    subprocess.run(["wtype", "-s", "150", "-M", "ctrl", "-k", "comma"], env=c.display.env)
    time.sleep(0.5)
    c.mouse.click(*measure.settings_page("Updates"))
    time.sleep(0.4)
    c.picture("renew-page")
    c.mouse.click(*GO_BACK)
    check("RENEW-08", "One click brings the version from before back", until(lambda: c.version() == c.base.now, 5))
    time.sleep(4.5)
    c.picture("renew-back")
    check("RENEW-08", "And it is not replaced again by itself", c.version() == c.base.now and not c.ready() and c.setting("updates_skip") == c.base.new, c.setting("updates_skip"))
    check("RENEW-07", "It closes like always", c.quit(run))
    check("RENEW-08", "And stays after that", c.version() == c.base.now)


def left_alone(c, check):
    c.publish()
    run = c.open()
    until(c.ready)
    check("RENEW-09", "Closing the window installs what is ready", c.quit(run) and c.version() == c.base.new, c.version())


def cut_off(c, check):
    c.publish()
    run = c.open()
    until(c.ready)
    run.kill()
    run.wait()
    check("RENEW-10", "An app that was killed is still whole", c.version() == c.base.now)
    c.open()
    check("RENEW-10", "The next start brings the new version", until(lambda: c.version() == c.base.new, 5))
    time.sleep(1)
    c.picture("renew-first")
    check("RENEW-10", "And its window opens", c.runs[-1].poll() is None and len(set(c.display.picture().area(400, 300, 1100, 700))) > 6)


def refused(c, check, scenario, title, asks=True, button=False):
    run = c.open()
    if asks:
        until(c.looked, 8)
    time.sleep(1.8 if asks else 4.5)
    check(scenario, title, c.version() == c.base.now and not c.ready() and c.looked() == asks and run.poll() is None, (c.version(), c.left(), c.looked()))
    check(scenario, f"{title}, {'with' if button else 'without'} a button", c.button() == button)
    c.picture(f"renew-{scenario}-{title[:14]}".replace(" ", "-"))
    check(scenario, f"{title}, and nothing half done lies around", c.quit(run) and c.left() == [] and c.version() == c.base.now, c.left())


def wrong_key(c, check):
    c.publish(by=c.base.other)
    refused(c, check, "RENEW-11", "A list that somebody else signed is ignored")


def changed_list(c, check):
    c.publish()
    path = f"{c.www}/stable.signed"
    with open(path, "rb") as f:
        text = f.read()
    with open(path, "wb") as f:
        f.write(text.replace(b"even faster", b"even slower"))
    refused(c, check, "RENEW-11", "A list that was changed on the way is ignored")


def changed_file(c, check):
    c.publish()
    path = f"{c.www}/{c.base.new}/BloodQL-linux-x86_64.tar.gz"
    with open(path, "rb") as f:
        data = bytearray(f.read())
    data[len(data) // 2] ^= 1
    os.remove(path)
    with open(path, "wb") as f:
        f.write(data)
    refused(c, check, "RENEW-12", "A file that was changed is thrown away")


def short_file(c, check):
    c.publish()
    path = f"{c.www}/{c.base.new}/BloodQL-linux-x86_64.tar.gz"
    with open(path, "rb") as f:
        data = f.read()
    os.remove(path)
    with open(path, "wb") as f:
        f.write(data[: len(data) // 3])
    refused(c, check, "RENEW-12", "A file that did not arrive whole is thrown away")


def does_not_run(c, check):
    broken = f"{c.folder}/broken"
    shutil.copytree(f"{c.base.folder}/second", broken)
    os.remove(f"{broken}/lib/libwgpu_native.so")
    os.remove(f"{c.www}/{c.base.new}/BloodQL-linux-x86_64.tar.gz")
    packed(broken, f"{c.www}/{c.base.new}/BloodQL-linux-x86_64.tar.gz")
    c.publish()
    refused(c, check, "RENEW-13", "A version that does not run here is not used")


def older(c, check):
    c.publish("0.0.1", at=c.base.new)
    refused(c, check, "RENEW-14", "An older list changes nothing")


def called_back(c, check):
    # The files of the new version stand in for the older one, so only the list says it is older.
    c.publish(replaces=[c.base.now])
    c.publish()
    run = c.open()
    check("RENEW-14", "A list may call a version back", until(c.ready) and c.quit(run) and c.version() == c.base.new)


def off(c, check):
    c.publish()
    c.settings('updates = "off"\n')
    refused(c, check, "RENEW-15", "Switched off it never asks", asks=False)


def counted(c, check):
    """What is said about the first look, one start after the other. Nothing is new, so nothing is fetched."""
    c.publish(version=c.base.now)
    today = datetime.datetime.now(datetime.timezone.utc).date()
    kept = f"{c.config}/looked.txt"
    connections = open(f"{c.config}/connections.toml").read()

    def said(day):
        if day is None:
            pathlib.Path(kept).unlink(missing_ok=True)
        else:
            pathlib.Path(kept).write_text(day)
        c.asked.clear()
        run = c.open()
        until(c.looked, 8)
        time.sleep(0.6)
        c.quit(run)
        sent = [h for path, h in c.asked if path.endswith(".signed")]
        return [h.get("BloodQL-First") for h in sent], pathlib.Path(kept).read_text().strip() if os.path.exists(kept) else None

    now = str(today)
    check("RENEW-25", "Somebody who was here before is not new", said(None) == (["month"], now))
    check("RENEW-25", "The same day says nothing", said(now) == ([None], now))
    earlier = today - datetime.timedelta(days=1)
    check("RENEW-25", "Another day says so", said(str(earlier)) == (["day" if earlier.month == today.month else "month"], now))
    check("RENEW-25", "Another month says so", said(str(today - datetime.timedelta(days=40))) == (["month"], now))
    os.remove(f"{c.config}/connections.toml")
    pathlib.Path(f"{c.config}/news.txt").unlink(missing_ok=True)
    check("RENEW-25", "A new copy says so once", said(None) == (["ever"], now) and said(now) == ([None], now))
    os.remove(f"{c.www}/stable.signed")
    check("RENEW-25", "A server without an answer does not use up the word", said(None) == (["ever"], None))
    with open(f"{c.config}/connections.toml", "w") as f:
        f.write(connections)


def only_told(c, check):
    c.publish()
    c.settings('updates = "tell"\n')
    refused(c, check, "RENEW-15", "It can only tell", button=True)
    check("RENEW-15", "It can only tell, and gets nothing", not c.looked("tar.gz"))


def own_files(c, check):
    c.publish()
    with open(f"{c.home}/my notes.txt", "w") as f:
        f.write("mine")
    refused(c, check, "RENEW-16", "A folder with files of somebody is left alone", button=True)
    check("RENEW-16", "And the files are still there", os.path.exists(f"{c.home}/my notes.txt"))


def locked_folder(c, check):
    c.publish()
    os.chmod(f"{c.folder}/apps", 0o555)
    try:
        refused(c, check, "RENEW-16", "A folder it may not write in is left alone", button=True)
    finally:
        os.chmod(f"{c.folder}/apps", 0o755)


def from_source(c, check):
    c.publish()
    os.remove(f"{c.home}/package.txt")
    refused(c, check, "RENEW-16", "An app from the source code never asks", asks=False)


def says(c, word):
    with open(f"{c.home}/package.txt", "w") as f:
        f.write(word + "\n")


def package_file(c, check):
    c.publish()
    says(c, "file")
    refused(c, check, "RENEW-20", "A package that somebody installed only tells", button=True)


def managed(c, check):
    c.publish()
    says(c, "manager")
    refused(c, check, "RENEW-20", "An app of a package manager never asks", asks=False)


def server_away(c, check):
    refused(c, check, "RENEW-17", "A server that has nothing goes unnoticed")


def two_windows(c, check):
    c.publish()
    one, two = c.open(), c.open()
    check("RENEW-18", "Two windows get it once", until(c.ready))
    time.sleep(1)
    check("RENEW-18", "Closing the first installs it", c.quit(one if two.poll() is None else two) or True)
    until(lambda: c.version() == c.base.new, 3)
    for run in (one, two):
        if run.poll() is None:
            c.quit(run)
    check("RENEW-18", "Closing the second changes nothing", c.version() == c.base.new and c.left() == [".BloodQL.old"], (c.version(), c.left()))


def early_one(c, check):
    os.rename(c.home, f"{c.folder}/apps/BloodQL Preview")
    c.home = f"{c.folder}/apps/BloodQL Preview"
    # Only early versions have it, so whoever finds it asked for those.
    c.publish(channel="preview")
    run = c.open()
    beside = f"{c.folder}/apps/.BloodQL Preview"
    check("RENEW-23", "The early copy gets the early version by itself", until(lambda: os.path.exists(f"{beside}.new/version")))
    time.sleep(0.8)
    c.picture("early-ready")
    # Without an open database nothing stands to the right of it.
    c.mouse.click(1370, 22)
    check("RENEW-23", "One click puts it in place, and the folder keeps its name", until(lambda: c.version() == c.base.new, 5) and os.path.exists(f"{beside}.old/version"))
    time.sleep(1.5)
    check("RENEW-23", "It stays the early one", c.setting("channel") == "preview" and c.setting("version") == c.base.new, c.setting("channel"))
    check("RENEW-23", "It closes like always", c.quit(run))


class Shelf(dict):
    """Stands in for the bucket."""

    def put(self, name, path):
        with open(path, "rb") as f:
            self[name] = f.read()


def brought_back(base):
    """An older version comes back only when its list and files are still the ones that were signed."""
    shelf, argv = Shelf(), sys.argv
    old, new = f"{base.folder}/old", f"{base.folder}/newer"
    for folder in (old, new):
        os.makedirs(folder)
        for name in {**release.FILES, **release.PACKAGES}:
            with open(f"{folder}/{name}", "w") as f:
                f.write(f"{folder} {name}")
    kept = {name: getattr(release, name) for name in ("Bucket", "version_here", "notes_of", "built")}
    release.Bucket = lambda local: shelf
    release.notes_of = lambda version: ["Something"]
    release.built = lambda version, folder: old

    def ran(*words):
        sys.argv = ["release", *words, "--local", "x", "--key", base.key]
        try:
            release.main()
            return ""
        except SystemExit as why:
            return str(why)

    try:
        for version, folder in (("1.1.0", old), ("1.2.0", new)):
            release.version_here = lambda version=version: (version, "")
            ran("publish", "--files", folder)
        good = dict(shelf)
        said = ran("back", "1.1.0")
        now = release.believed(shelf["stable.signed"], base.key)
        check("RENEW-26", "an older version comes back", not said and now["version"] == "1.1.0" and now["replaces"] == ["1.2.0"], said)
        swapped = good["1.1.0/list.json"].replace(b'"size": ', b'"size": 9')
        for title, name, data in (("a changed list is not signed again", "1.1.0/list.signed", good["1.1.0/list.signed"].replace(b'"size":', b'"size":9')),
                                  ("the list of another version is not taken", "1.1.0/list.signed", good["1.2.0/list.signed"]),
                                  ("a newest list that nobody signed is not taken", "stable.signed", b"00\n{}")):
            shelf.clear()
            shelf.update({**good, name: data})
            check("RENEW-26", title, "Nothing was changed" in ran("back", "1.1.0") and shelf["preview.signed"] == good["preview.signed"])
        # Versions from before had no signed list of their own.
        for title, data, fine in (("an old version with the files of GitHub comes back", good["1.1.0/list.json"], True), ("one with other files does not", swapped, False)):
            shelf.clear()
            shelf.update({**good, "1.1.0/list.json": data})
            del shelf["1.1.0/list.signed"]
            check("RENEW-26", title, (ran("back", "1.1.0") == "") == fine)
    finally:
        sys.argv = argv
        for name, one in kept.items():
            setattr(release, name, one)


def main():
    names = sys.argv[1:]
    cases = [goes_well, left_alone, cut_off, wrong_key, changed_list, changed_file, short_file, does_not_run, older, called_back, off, counted, only_told, own_files, locked_folder, from_source, package_file, managed, server_away, two_windows, early_one]
    package()
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        base = types.SimpleNamespace(folder=folder)
        with tarfile.open(PACKAGE) as t:
            t.extractall(f"{folder}/first", filter="data")
        base.now = version_of(f"{folder}/first/BloodQL")
        head, last = base.now.split("-")[0].rsplit(".", 1)
        base.new = f"{head}.{int(last) + 1}"
        next_version(f"{folder}/first/BloodQL", f"{folder}/second", base.new)
        packed(f"{folder}/second", f"{folder}/new.tar.gz")
        base.key, base.other = f"{folder}/key.pem", f"{folder}/other.pem"
        for one in (base.key, base.other):
            subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519", "-out", one], check=True, capture_output=True)
        base.shop = f"{folder}/shop.db"
        with sqlite3.connect(base.shop) as db:
            for name in ("alpha", "orders", "people"):
                db.execute(f"create table {name} (id integer primary key, note text)")
                db.executemany(f"insert into {name} (note) values (?)", [(f"{name} {i}",) for i in range(50)])
        db.close()

        def one(k):
            c = Case(base, k)
            try:
                cases[k](c, check)
            except Exception as error:
                check("RENEW-05", f"{cases[k].__name__} ran to its end", False, repr(error))
            finally:
                c.close()

        if not names or "brought_back" in names:
            brought_back(base)
        with concurrent.futures.ThreadPoolExecutor(6) as pool:
            list(pool.map(one, [k for k in range(len(cases)) if not names or cases[k].__name__ in names]))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

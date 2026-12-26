"""Installs the finished version and the one for early versions side by side, from a server on this computer, and uses both at once."""
import functools
import http.server
import os
import re
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time

import measure
import release
import updates

ROOT = measure.ROOT
LOOKS = os.environ.get("BLOODQL_PICTURES")


def check(title, good, about="", name="RENEW-22"):
    updates.check(name, title, good, about)


def read(path):
    try:
        with open(path) as f:
            return f.read()
    except OSError:
        return ""


def main():
    updates.package()
    now = updates.version_of(os.path.join(ROOT, "build", "pack", "BloodQL"))
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        home, www = f"{folder}/home", f"{folder}/www/releases"
        os.makedirs(f"{www}/{now}")
        os.makedirs(f"{home}/bin")
        shutil.copy2(updates.PACKAGE, f"{www}/{now}/")
        what = release.described(now, "2026-12-26", ["Early"], f"{www}/{now}", ())
        for name in ("latest", "preview"):
            with open(f"{www}/{name}.txt", "w") as f:
                f.write(release.plain(what))

        class Quiet(http.server.SimpleHTTPRequestHandler):
            def log_message(self, *_):
                pass

        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Quiet, directory=f"{folder}/www"))
        threading.Thread(target=server.serve_forever, daemon=True).start()
        place = f"http://127.0.0.1:{server.server_port}"
        # A keyring in one file for each password, which says what was asked of it.
        with open(f"{home}/bin/secret-tool", "w") as f:
            f.write('#!/bin/bash\nfor last; do :; done\nf="$HOME/ring/${last//[\\/#]/_}"\nmkdir -p "$HOME/ring"\n'
                    'case "$1" in lookup) cat "$f" 2>/dev/null ;; store) cat > "$f" ;; clear) rm -f "$f" ;; esac\n')
        os.chmod(f"{home}/bin/secret-tool", 0o755)
        clean = {k: v for k, v in os.environ.items() if not k.startswith(("BLOODQL_", "XDG_CONFIG", "XDG_DATA"))}
        env = dict(clean, HOME=home, PATH=f"{home}/bin:{os.environ['PATH']}", BLOODQL_PLACE=place)

        def install(*words):
            return subprocess.run(["sh", "-s", *words], stdin=open(f"{ROOT}/packaging/install.sh"), env=env, capture_output=True, text=True, timeout=60)

        first, second, wrong = install(), install("preview"), install("nightly")
        opt, menu = f"{home}/.local/opt", f"{home}/.local/share/applications"
        check("Both are installed", first.returncode == 0 and second.returncode == 0 and sorted(os.listdir(opt)) == ["BloodQL", "BloodQL Preview"], first.stderr + second.stderr)
        check("Another word installs nothing", wrong.returncode != 0 and "preview" in wrong.stderr, wrong.stderr)
        stable, early = read(f"{menu}/bloodql.desktop"), read(f"{menu}/bloodql-preview.desktop")
        check("Each has a line of its own in the menu", "Name=BloodQL\n" in stable and "Name=BloodQL Preview\n" in early and '/BloodQL Preview/bloodql" %u' in early)
        check("Files and links keep opening in the finished one", "x-scheme-handler" in stable and "x-scheme-handler" not in early)
        check("Each has a name of its own in the terminal", all(updates.version_of(os.path.dirname(os.path.realpath(f"{home}/.local/bin/{n}"))) == now for n in ("bloodql", "bloodql-preview")) and os.path.realpath(f"{home}/.local/bin/bloodql") != os.path.realpath(f"{home}/.local/bin/bloodql-preview"))

        config, other = f"{home}/.config/bloodql", f"{home}/.config/bloodql-preview"
        shop = f"{folder}/shop.db"
        with sqlite3.connect(shop) as db:
            db.executescript("create table people (id integer primary key, name text); insert into people values (1, 'Ana'), (2, 'Bo')")
        os.makedirs(config)
        os.makedirs(f"{home}/ring")
        with open(f"{config}/connections.toml", "w") as f:
            f.write(f'[[connection]]\nid = "shop"\nname = "Shop"\nengine = "sqlite"\nlabel = "local"\nchanges = "ask"\nfile = "{shop}"\n')
            f.write('[[connection]]\nid = "far"\nname = "Clinic"\nengine = "postgres"\nlabel = "local"\nchanges = "ask"\nhost = "db.example.com"\nport = "5432"\ndatabase = "clinic"\nuser = "ana"\n')
        with open(f"{home}/ring/far", "w") as f:
            f.write("hush-1")
        saved = read(f"{config}/connections.toml")

        os.makedirs(f"{folder}/run")
        display = measure.Display(f"{folder}/run")
        display.env.pop("BLOODQL_HOME", None)
        display.env.update(HOME=home, PATH=env["PATH"], BLOODQL_UPDATES="http://127.0.0.1:9")
        display.env.pop("XDG_CONFIG_HOME", None)
        mouse = measure.Mouse(display)

        def picture(name):
            if LOOKS:
                subprocess.run(["grim", f"{LOOKS}/{name}.png"], env=display.env)

        runs = []
        try:
            for name in ("BloodQL", "BloodQL Preview"):
                runs.append(subprocess.Popen([f"{opt}/{name}/bloodql"], env=display.env, cwd="/", stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL))
                time.sleep(1.2)
            check("Both are open at once", all(r.poll() is None for r in runs))
            check("Each has settings of its own", updates.until(lambda: os.path.exists(f"{config}/settings.toml") and os.path.exists(f"{other}/settings.toml"), 5))
            check("The early one takes early versions", 'channel = "preview"' in read(f"{other}/settings.toml") and 'channel = "stable"' in read(f"{config}/settings.toml"))
            tree = subprocess.run(["swaymsg", "-t", "get_tree"], env=display.env, capture_output=True, text=True).stdout
            check("The desktop tells them apart", {("bloodql", "BloodQL"), ("bloodql-preview", "BloodQL Preview")} == set(zip(re.findall(r'"app_id": "([^"]*)"', tree), re.findall(r'"name": "(BloodQL[^"]*)"', tree))), re.findall(r'"app_id": "[^"]*"|"name": "[^"]*"', tree))
            picture("beside-first")
            # The finished one closes, so that the early one has the whole screen.
            runs[0].kill()
            runs[0].wait()
            time.sleep(0.8)
            mouse.click(872, 581)
            time.sleep(0.9)
            picture("beside-import")
            subprocess.run(["wtype", "-s", "150", "-k", "Return"], env=display.env)
            added = updates.until(lambda: read(f"{other}/connections.toml").count("[[connection]]") == 2, 4)
            time.sleep(0.8)
            picture("beside-added")
            there = read(f"{other}/connections.toml")
            ids = re.findall(r'^id = "([^"]*)"', there, re.M)
            check("The early one brings in the databases of the finished one", added and 'name = "Shop"' in there and 'name = "Clinic"' in there and not {"shop", "far"} & set(ids), there)
            check("Their passwords come along, each in a place of its own", updates.until(lambda: any(read(f"{home}/ring/{i}") == "hush-1" for i in ids), 4) and read(f"{home}/ring/far") == "hush-1", os.listdir(f"{home}/ring"))
            for step in sys.argv[1:]:
                if step.startswith("at"):
                    mouse.click(*map(int, step[2:].split(",")))
                else:
                    subprocess.run(["wtype", "-s", "100", *step.split("+")], env=display.env)
                time.sleep(0.7)
                picture(f"beside-{step.replace(',', '-')}")
        finally:
            for run in runs:
                run.kill()
                run.wait()
            display.close()
            server.shutdown()
        check("What the finished one had is untouched", read(f"{config}/connections.toml") == saved)
    return 1 if updates.failed else 0


if __name__ == "__main__":
    sys.exit(main())

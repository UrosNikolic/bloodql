"""Updates the real Mac app from a server on the same Mac. There is nobody to click there, so it closes and opens the app."""
import functools
import http.server
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

import release

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
failed = 0


def check(title, good, about=""):
    global failed
    failed += 0 if good else 1
    print(f"RENEW-19 {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}", flush=True)


def run(*args, **more):
    return subprocess.run(args, check=True, capture_output=True, text=True, **more).stdout


def version_of(app):
    return run(f"{app}/Contents/MacOS/BloodQL", "--version").removeprefix("BloodQL ").strip()


def until(what, seconds=30):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if what():
            return True
        time.sleep(0.1)
    return False


def running(folder):
    out = subprocess.run(["pgrep", "-f", f"{folder}/BloodQL.app/Contents/MacOS/BloodQL"], capture_output=True, text=True).stdout.split()
    return [int(p) for p in out]


def main():
    path = os.path.join(ROOT, "app", "news.blood")
    with open(path) as f:
        text = f.read()
    now = re.search(r'pub const VERSION: str = "([^"]*)"', text).group(1)
    head, last = now.split("-")[0].rsplit(".", 1)
    new = f"{head}.{int(last) + 1}"
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        folder = os.path.realpath(folder)
        archive = os.path.join(ROOT, "build", "release", "BloodQL-macos-arm64.zip")
        kept = f"{folder}/kept.zip"
        shutil.copy2(archive, kept)
        os.makedirs(f"{folder}/www/releases/{new}")
        try:
            with open(path, "w") as f:
                f.write(text.replace(f'VERSION: str = "{now}"', f'VERSION: str = "{new}"'))
            run("bin/pack", cwd=ROOT)
            shutil.move(archive, f"{folder}/www/releases/{new}/BloodQL-macos-arm64.zip")
        finally:
            with open(path, "w") as f:
                f.write(text)
            shutil.copy2(kept, archive)
        os.makedirs(f"{folder}/apps")
        run("/usr/bin/ditto", "-x", "-k", kept, f"{folder}/apps")
        app = f"{folder}/apps/BloodQL.app"
        check("The package says which version it is", version_of(app) == now)
        key = f"{folder}/key.pem"
        with open(key, "w") as f:
            f.write(release.fresh_key())
        what = release.described(new, "2026-12-24", ["Tables open even faster"], f"{folder}/www/releases/{new}")
        with open(f"{folder}/www/releases/stable.signed", "wb") as f:
            f.write(release.signed(what, key))
        server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(http.server.SimpleHTTPRequestHandler, directory=f"{folder}/www"))
        threading.Thread(target=server.serve_forever, daemon=True).start()
        os.makedirs(f"{folder}/home")
        settings = {"BLOODQL_HOME": f"{folder}/home", "BLOODQL_UPDATES": f"http://127.0.0.1:{server.server_port}", "BLOODQL_UPDATES_KEY": release.public_of(key)}
        opening = [w for k, v in settings.items() for w in ("--env", f"{k}={v}")]
        run("open", "-n", *opening, app)
        check("The app opens", until(lambda: running(f"{folder}/apps")))
        ready = f"{folder}/apps/.BloodQL.app.new/version"
        check("The new version gets ready by itself", until(lambda: os.path.exists(ready), 60), os.listdir(f"{folder}/apps"))
        check("The version that runs stays until then", version_of(app) == now)
        for pid in running(f"{folder}/apps"):
            os.kill(pid, 9)
        time.sleep(1)
        run("open", "-n", *opening, app)
        check("The next start brings the new version", until(lambda: version_of(app) == new), version_of(app))
        time.sleep(4)
        check("And it opens", len(running(f"{folder}/apps")) == 1, running(f"{folder}/apps"))
        os.makedirs(os.path.join(ROOT, "build", "pictures"), exist_ok=True)
        subprocess.run(["screencapture", "-x", os.path.join(ROOT, "build", "pictures", "updated.png")])
        check("It is signed and whole", subprocess.run(["codesign", "--verify", "--deep", "--strict", app]).returncode == 0)
        check("The version from before is kept", version_of(f"{folder}/apps/.BloodQL.app.old/app/BloodQL.app") == now)
        for pid in running(f"{folder}/apps"):
            os.kill(pid, 9)
        server.shutdown()
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

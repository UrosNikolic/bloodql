"""Asks a real Convex deployment, through the engine of BloodQL, for everything that BloodQL can do with one. Run it
before a release, on a server of your own and on a deployment in the cloud.

    BLOODQL_CONVEX=https://happy-animal-123.eu-west-1.convex.cloud python3 tools/convex.py
    BLOODQL_CONVEX=http://127.0.0.1:3210 BLOODQL_CONVEX_KEY_FILE=admin_key.txt python3 tools/convex.py

Without a file the key comes from the keyring, saved with
    secret-tool store --label="BloodQL Convex tests" app bloodql-convex-test

A second deployment in BLOODQL_CONVEX_TWIN, with its key in BLOODQL_CONVEX_TWIN_KEY, also gets copies of the tables. It is
emptied for that.

USE A DEPLOYMENT THAT IS ONLY FOR TESTS. This replaces its code and schema and fills its tables anew. It stops before it
changes anything when it finds a table that is not its own. Names after the command run only those checks. It takes
about three minutes.
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor

import convex_lab, convex_reader

HERE = os.path.dirname(os.path.abspath(__file__))
APP = os.path.join(os.path.dirname(HERE), "app")
CHECKS = os.path.join(HERE, "convex_checks")
OURS = {"customers", "orders", "products", "everything", "events", "loose", "bql_check", "bql_pace", "bql_made", "bql_shops", "bql_sales"}

# Each has a name, the scenarios it stands for, and what comes after its name. The first ones only read the tables, so
# they go side by side. The next ones write to tables that the others look at, so they go one after the other.
READS = [
    ("against", "CONVEX-07 CONVEX-08", ["400", "1"]),
    ("missing", "CONVEX-09", []),
    ("plain", "CONVEX-35", []),
    ("calls", "CONVEX-11", []),
    ("fill", "CONVEX-11", []),
    ("script", "CONVEX-10", []),
    ("words", "CONVEX-17", []),
    ("cost", "CONVEX-33 CONVEX-47", []),
    ("agent", "CONVEX-16", []),
    ("boards", "CONVEX-38", []),
]
WRITES = [
    ("same", "CONVEX-07", []),
    ("mixed", "CONVEX-07", []),
    ("nothing", "CONVEX-09", []),
    ("write", "CONVEX-08 CONVEX-18 CONVEX-39 CONVEX-46", []),
    ("live", "CONVEX-20", []),
    ("links", "CONVEX-41", []),
    ("bring", "CONVEX-21", []),
    ("stops", "CONVEX-22", []),
    ("saved", "CONVEX-23", []),
    ("crowd", "CONVEX-48", []),
    ("busy", "CONVEX-24", []),
    ("cross", "CONVEX-25 MOVE-08", []),
    ("ids", "CONVEX-26", []),
    ("asks", "CONVEX-44", []),
    ("twin", "CONVEX-27", []),
]
# This one touches no table of the others, and the last one pauses a server of our own, so nothing goes on beside it.
APART = [("transfer", "CONVEX-19", []), ("reader", "CONVEX-30", [])]
ALONE = [("told", "CONVEX-12 CONVEX-28", []), ("server", "CONVEX-13 CONVEX-14 CONVEX-15 CONVEX-29", []), ("restore", "CONVEX-32", [])]
# What only the window shows. It opens the program on screens of its own, so it needs `bin/build` first.
WINDOW = ("window", "CONVEX-34 CONVEX-37 CONVEX-43 CONVEX-45 KEYS-06 MAP-45 MOVE-09 SWEEP-10", [])


def library(folder):
    """The engines as one library that Python can call."""
    with open(os.path.join(APP, "package.blood")) as f:
        sources = re.findall(r'"(engines/[a-z0-9_]+\.c)"', f.read())

    def one(source):
        out = os.path.join(folder, os.path.basename(source) + ".o")
        subprocess.run(
            ["cc", "-w", "-std=gnu17", "-O1", "-D_GNU_SOURCE", "-fPIC", f"-I{APP}/vendor/include", "-c", os.path.join(APP, source), "-o", out], check=True
        )
        return out

    with ThreadPoolExecutor(6) as pool:
        objects = list(pool.map(one, sources))
    out = os.path.join(folder, "engines.so")
    libraries = ["-lpq", "-lpgcommon", "-lpgport", "-lssl", "-lcrypto", "-lsqlite3", "-lm", "-ldl", "-lpthread"]
    subprocess.run(["cc", "-shared", "-o", out, *objects, f"-L{APP}/vendor/lib", "-Wl,-Bsymbolic", *libraries], check=True)
    return out


def key_of(url):
    path = os.environ.get("BLOODQL_CONVEX_KEY_FILE", "")
    if path:
        with open(path) as f:
            return f.read().strip()
    return subprocess.run(["secret-tool", "lookup", "app", "bloodql-convex-test"], capture_output=True, text=True).stdout.strip()


def check(one, env):
    name, scenarios, more = one
    path, most = (os.path.join(CHECKS, name + ".py"), 240) if one is not WINDOW else (os.path.join(HERE, "convex_window.py"), 600)
    began = time.time()
    try:
        ran = subprocess.run([sys.executable, path, *more], env=env, capture_output=True, text=True, timeout=most)
        said, good = ran.stdout + ran.stderr, ran.returncode == 0
    except subprocess.TimeoutExpired as e:
        said, good = f"{(e.stdout or b'').decode(errors='replace')[-2000:]}\nBAD it took too long", False
    # No answer may ever show the key, and a check that failed shows what it saw.
    said = said.replace(env["BLOODQL_CONVEX_KEY"], "KEY")
    print(f"{'pass' if good else 'FAIL'}  {name:9} {scenarios}, {time.time() - began:.0f} s", flush=True)
    if not good:
        lines = said.splitlines()
        wrong = [line for line in lines if line.startswith(("BAD", "DIFF", "FAIL", "      it saw"))]
        print("\n".join("      " + line[:400] for line in (wrong[:12] or lines[-12:])), flush=True)
    return good


def main():
    url = os.environ.get("BLOODQL_CONVEX", "").rstrip("/")
    key = key_of(url) if url else ""
    if not url or not key:
        print(__doc__)
        return 2
    lab = convex_lab.Convex(url, key)
    strange = sorted(set(lab.tables()) - OURS)
    if strange:
        print(f"This deployment has tables that these checks did not make, such as {strange[0]}, so nothing was touched.")
        return 2
    only = set(sys.argv[1:])
    pick = lambda all: [one for one in all if not only or one[0] in only]
    with tempfile.TemporaryDirectory(prefix="bloodql-convex", dir=os.environ.get("BLOODQL_SCRATCH")) as folder:
        env = {**os.environ, "BLOODQL_CONVEX": url, "BLOODQL_CONVEX_KEY": key, "BLOODQL_ENGINES": library(folder), "BLOODQL_FOLDER": folder}
        # A server of our own keeps its secret beside its key, and that makes a key that only reads.
        home = os.path.dirname(os.environ.get("BLOODQL_CONVEX_KEY_FILE", ""))
        if home and os.path.exists(os.path.join(home, "secret.txt")):
            env["BLOODQL_CONVEX_READER"] = convex_reader.reader_key(*(open(os.path.join(home, f)).read().strip() for f in ("instance_name.txt", "secret.txt")))
        lab.push(*convex_lab.project())
        subprocess.run([sys.executable, os.path.join(CHECKS, "seed.py")], env=env, check=True)
        with ThreadPoolExecutor(4) as pool:
            apart = [pool.submit(check, one, env) for one in pick(APART)]
            good = list(pool.map(lambda one: check(one, env), pick(READS)))
            good += [check(one, env) for one in pick(WRITES)]
            good += [one.result() for one in apart]
        good += [check(one, env) for one in pick(ALONE)]
        subprocess.run([sys.executable, os.path.join(CHECKS, "seed.py")], env=env, check=True)
        if pick([WINDOW]):
            if os.path.exists(os.path.join(os.path.dirname(HERE), "build", "bloodql")) and shutil.which("sway"):
                good.append(check(WINDOW, env))
                subprocess.run([sys.executable, os.path.join(CHECKS, "seed.py")], env=env, check=True)
            else:
                print("skip  window    needs the program in build/bloodql, and sway")
    print(f"{sum(good)} of {len(good)} are fine")
    return 0 if all(good) else 1


if __name__ == "__main__":
    sys.exit(main())

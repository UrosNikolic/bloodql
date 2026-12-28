"""Writes and signs the list of what is new, and puts versions where people and the app get them.

The app only believes a list that carries this signature. The key is on the computer of whoever releases, nowhere else.
See docs/RELEASING.md.
"""
import argparse
import datetime
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

# The app takes one of these when it updates itself.
FILES = {"BloodQL-linux-x86_64.tar.gz": ("linux", "x86_64", "tar.gz"), "BloodQL-macos-arm64.zip": ("macos", "arm64", "zip")}
# These are for people to fetch. They stand in a part of the list of their own, which the app does not read.
PACKAGES = {"BloodQL-macos-arm64.dmg": ("dmg", "arm64"), "BloodQL-linux-x86_64.deb": ("deb", "x86_64"), "BloodQL-linux-x86_64.rpm": ("rpm", "x86_64"), "BloodQL-linux-x86_64.AppImage": ("appimage", "x86_64")}


def openssl():
    """A real OpenSSL. The one that comes with a Mac cannot do this kind of key."""
    for path in ("/opt/homebrew/opt/openssl@3/bin/openssl", "/usr/local/opt/openssl@3/bin/openssl"):
        if os.path.exists(path):
            return path
    return "openssl"


def fresh_key():
    """A key for tests."""
    return subprocess.run([openssl(), "genpkey", "-algorithm", "ed25519"], check=True, capture_output=True, text=True).stdout


def described(version, date, notes, folder, replaces=()):
    """The list for the files of one version, which lie in `folder`."""
    def found(names):
        for name, about in names.items():
            path = os.path.join(folder, name)
            if os.path.exists(path):
                with open(path, "rb") as f:
                    data = f.read()
                yield about, {"url": f"/releases/{version}/{name}", "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}

    files = [{"os": system, "arch": arch, "kind": kind, **rest} for (system, arch, kind), rest in found(FILES)]
    packages = [{"kind": kind, "arch": arch, **rest} for (kind, arch), rest in found(PACKAGES)]
    return {"version": version, "date": date, "notes": list(notes), "replaces": list(replaces), "files": files, "packages": packages}


def signed(what, key):
    """The signature on the first line and the list after it. The key never leaves its file."""
    text = json.dumps(what, ensure_ascii=False, separators=(",", ":")).encode()
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        path = os.path.join(folder, "list")
        with open(path, "wb") as f:
            f.write(text)
        mark = subprocess.run([openssl(), "pkeyutl", "-sign", "-inkey", key, "-rawin", "-in", path], check=True, capture_output=True).stdout
    return mark.hex().encode() + b"\n" + text


def believed(data, key):
    """What such a signed list says, or nothing when this key did not sign it."""
    mark, _, text = data.partition(b"\n")
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        path, sign = os.path.join(folder, "list"), os.path.join(folder, "mark")
        with open(path, "wb") as f:
            f.write(text)
        try:
            with open(sign, "wb") as f:
                f.write(bytes.fromhex(mark.decode()))
        except ValueError:
            return None
        done = subprocess.run([openssl(), "pkeyutl", "-verify", "-inkey", key, "-rawin", "-in", path, "-sigfile", sign], capture_output=True)
    return json.loads(text) if done.returncode == 0 else None


def public_of(key):
    """The public half, as the app has it."""
    return subprocess.run([openssl(), "pkey", "-in", key, "-pubout", "-outform", "DER"], check=True, capture_output=True).stdout[-32:].hex()


ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KEY = os.path.expanduser("~/.config/bloodql-release/key.pem")
BUCKET = "bloodql-releases"


def stop(why):
    sys.exit(why)


def plain(what):
    """The same list for a shell script, one file on each line."""
    every = [(f["os"], f) for f in what["files"]] + [(f["kind"], f) for f in what.get("packages", [])]
    return "".join(f"{kind} {f['arch']} {what['version']} {f['url']} {f['size']} {f['sha256']}\n" for kind, f in every)


class Bucket:
    """Where the files are. `local` is the stand-in that wrangler keeps for tests."""

    def __init__(self, local):
        self.command = ["wrangler"] if shutil.which("wrangler") else ["npx", "--yes", "wrangler"]
        self.where = ["--local", "--persist-to", os.path.abspath(local)] if local else ["--remote"]

    def run(self, does, name, path):
        # Wrangler leaves a folder of its own wherever it runs.
        return subprocess.run([*self.command, "r2", "object", does, f"{BUCKET}/{name}", "--file", os.path.abspath(path), *self.where], cwd=tempfile.gettempdir(), capture_output=True, text=True)

    def put(self, name, path):
        done = self.run("put", name, path)
        if done.returncode != 0:
            stop(f"{name} could not be put into the bucket.\n{done.stdout[-800:]}{done.stderr[-800:]}")
        print(f"Put {name}")

    def get(self, name):
        with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
            path = os.path.join(folder, "file")
            done = self.run("get", name, path)
            if done.returncode != 0 or not os.path.exists(path):
                return None
            with open(path, "rb") as f:
                return f.read()


def announce(bucket, what, channel, key):
    """Tells everybody, with the list for the app last, when everything else is in place."""
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        def write(name, data):
            path = os.path.join(folder, os.path.basename(name))
            with open(path, "wb") as f:
                f.write(data)
            bucket.put(name, path)

        if channel == "stable":
            write("latest.json", json.dumps(what, ensure_ascii=False, indent=1).encode())
            write("latest.txt", plain(what).encode())
            # Whoever takes early versions gets the finished one as well.
            write("preview.signed", signed(what, key))
        # What the installer for early versions reads.
        write("preview.txt", plain(what).encode())
        write(f"{channel}.signed", signed(what, key))


def version_here():
    with open(os.path.join(ROOT, "app", "news.blood")) as f:
        text = f.read()
    return re.search(r'pub const VERSION: str = "([^"]*)"', text).group(1), re.search(r'pub const KEY: str = "([^"]*)"', text).group(1)


def notes_of(version):
    path = os.path.join(ROOT, "docs", "releases", version + ".md")
    if not os.path.exists(path):
        stop(f"Write what is new in {path} first, one point on each line that begins with a dash.")
    with open(path) as f:
        return [line[2:].strip() for line in f if line.startswith("- ")]


def git(*words):
    return subprocess.run(["git", *words], cwd=ROOT, check=True, capture_output=True, text=True).stdout.strip()


def built(version, folder):
    """Fetches what GitHub built from the tag of this version."""
    tag = "v" + version
    commit = git("rev-list", "-n", "1", tag)
    runs = json.loads(subprocess.run(["gh", "run", "list", "--workflow", "packages.yml", "--commit", commit, "--json", "databaseId,conclusion,headBranch"], cwd=ROOT, check=True, capture_output=True, text=True).stdout)
    good = [r for r in runs if r["conclusion"] == "success" and r["headBranch"] == tag]
    if not good:
        stop(f"GitHub has not finished building {tag} yet, or it failed. Look with gh run list --workflow packages.yml")
    subprocess.run(["gh", "run", "download", str(good[0]["databaseId"]), "--dir", folder], cwd=ROOT, check=True)
    flat = os.path.join(folder, "flat")
    os.makedirs(flat)
    for at, _, names in os.walk(folder):
        for name in names:
            if (name in FILES or name in PACKAGES) and at != flat:
                shutil.move(os.path.join(at, name), os.path.join(flat, name))
    return flat


def main():
    ask = argparse.ArgumentParser(prog="bin/release", description="Publishes the version in app/news.blood, or brings back an older one.")
    ask.add_argument("what", choices=["publish", "back"])
    ask.add_argument("version", nargs="?", help="the version to bring back")
    ask.add_argument("--files", help="a folder with the packages, instead of what GitHub built from the tag")
    ask.add_argument("--local", help="a folder for a stand-in of the bucket, for trying this out")
    ask.add_argument("--key", default=KEY)
    said = ask.parse_args()
    version, key = version_here()
    if not os.path.exists(said.key):
        stop(f"The key for signing is not in {said.key}")
    if public_of(said.key) != key and not said.local:
        stop("This key is not the one the app believes.")
    if said.files and not said.local:
        stop("Only what GitHub built from a tag goes out to people. --files is for trying things out with --local.")
    bucket = Bucket(said.local)
    today = datetime.date.today().isoformat()
    if said.what == "back":
        old = bucket.get(f"{said.version}/list.json") if said.version else None
        now = bucket.get("stable.signed")
        if not old or not now:
            stop("Say which version to bring back, such as bin/release back 1.2.0")
        # Whoever can write to the bucket could have changed these, and signing them again would make people take it.
        mark = bucket.get(f"{said.version}/list.signed")
        what, bad = believed(mark, said.key) if mark else json.loads(old), believed(now, said.key)
        if not what or not bad or what["version"] != said.version:
            stop(f"The list of {said.version} or the one of now is not the one that was signed. Nothing was changed.")
        if not mark:
            # Versions up to 0.9.20 have no signed list of their own, so GitHub has to know every file.
            with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
                real = described(said.version, what["date"], what["notes"], built(said.version, folder))
            if (real["files"], real["packages"]) != (what["files"], what["packages"]):
                stop(f"The files of {said.version} are not the ones that GitHub built. Nothing was changed.")
        what["replaces"] = sorted({bad["version"], *bad.get("replaces", [])} - {what["version"]})
        what["date"] = today
        announce(bucket, what, "stable", said.key)
        print(f"{what['version']} is the newest again. {', '.join(what['replaces'])} goes back to it by itself.")
        return
    if bucket.get(f"{version}/list.json"):
        stop(f"{version} is out already. Files of a version never change, so give this one a new number.")
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        files = said.files or built(version, folder)
        what = described(version, today, notes_of(version), files)
        every = what["files"] + what["packages"]
        missing = {*FILES, *PACKAGES} - {f["url"].rsplit("/", 1)[1] for f in every}
        if missing and not said.local:
            stop(f"{', '.join(sorted(missing))} is missing.")
        for f in every:
            name = f["url"].rsplit("/", 1)[1]
            bucket.put(f"{version}/{name}", os.path.join(files, name))
        with tempfile.TemporaryDirectory(prefix="bloodql-") as other:
            path = os.path.join(other, "list.json")
            with open(path, "w") as f:
                json.dump(what, f, ensure_ascii=False)
            bucket.put(f"{version}/list.json", path)
            path = os.path.join(other, "list.signed")
            with open(path, "wb") as f:
                f.write(signed(what, said.key))
            bucket.put(f"{version}/list.signed", path)
    announce(bucket, what, "preview" if "-" in version else "stable", said.key)
    print(f"{version} is out.")


if __name__ == "__main__":
    main()

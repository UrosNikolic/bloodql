"""Writes and signs the list of what is new. The app only believes a list that carries this signature."""
import hashlib
import json
import os
import subprocess
import tempfile

FILES = {"BloodQL-linux-x86_64.tar.gz": ("linux", "x86_64", "tar.gz"), "BloodQL-macos-arm64.zip": ("macos", "arm64", "zip")}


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
    files = []
    for name, (system, arch, kind) in FILES.items():
        path = os.path.join(folder, name)
        if not os.path.exists(path):
            continue
        with open(path, "rb") as f:
            data = f.read()
        files.append({"os": system, "arch": arch, "kind": kind, "url": f"/releases/{version}/{name}", "size": len(data), "sha256": hashlib.sha256(data).hexdigest()})
    return {"version": version, "date": date, "notes": list(notes), "replaces": list(replaces), "files": files}


def signed(what, key):
    """The signature on the first line and the list after it. The key never leaves its file."""
    text = json.dumps(what, ensure_ascii=False, separators=(",", ":")).encode()
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        path = os.path.join(folder, "list")
        with open(path, "wb") as f:
            f.write(text)
        mark = subprocess.run([openssl(), "pkeyutl", "-sign", "-inkey", key, "-rawin", "-in", path], check=True, capture_output=True).stdout
    return mark.hex().encode() + b"\n" + text


def public_of(key):
    """The public half, as the app has it."""
    return subprocess.run([openssl(), "pkey", "-in", key, "-pubout", "-outform", "DER"], check=True, capture_output=True).stdout[-32:].hex()

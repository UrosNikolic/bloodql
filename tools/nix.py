"""Brings the version that is out right now into nix/release.json, which the flake installs from.
It is a step of every release, and .github/workflows/nix.yml opens that version on NixOS before it is merged.

    python3 tools/nix.py
"""
import base64
import json
import os
import urllib.request

import systems

FILE = os.path.join(systems.ROOT, "nix", "release.json")


def main():
    asks = urllib.request.Request(f"{systems.SITE}/releases/latest.json", headers={"User-Agent": "bloodql-nix"})
    with urllib.request.urlopen(asks, timeout=60) as r:
        out = json.load(r)
    good = next(f["sha256"] for f in out["files"] if f["os"] == "linux" and f["arch"] == "x86_64")
    text = json.dumps({"version": out["version"], "hash": "sha256-" + base64.b64encode(bytes.fromhex(good)).decode()}, indent=2) + "\n"
    with open(FILE) as f:
        if f.read() == text:
            print(f"nix/release.json has {out['version']} already.")
            return
    with open(FILE, "w") as f:
        f.write(text)
    print(f"nix/release.json has {out['version']} now. Commit it, and Nix installs it from then on.")


if __name__ == "__main__":
    main()

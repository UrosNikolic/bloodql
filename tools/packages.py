"""Checks what is in the package beside the app, and that a library with the wrong licence stops it."""
import json
import os
import subprocess
import sys
import tempfile

import licences

failed = 0


def check(name, title, good, about=""):
    global failed
    failed += 0 if good else 1
    print(f"{name} {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}", flush=True)


def collected(root, out):
    """Runs the collector against a folder that stands in for the project."""
    code = f"import sys; sys.path.insert(0, {os.path.join(licences.ROOT, 'tools')!r}); import licences; licences.ROOT = {root!r}; licences.collect({out!r})"
    return subprocess.run([sys.executable, "-c", code], capture_output=True, text=True)


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as folder:
        # The same project, with copies of the two files that change.
        for name in ("bin", "assets", "LICENSE"):
            os.symlink(os.path.join(licences.ROOT, name), f"{folder}/{name}")
        os.makedirs(f"{folder}/app")
        os.makedirs(f"{folder}/vendor/wgpu")
        os.symlink(os.path.join(licences.ROOT, "app", "vendor"), f"{folder}/app/vendor")
        os.symlink(os.path.join(licences.ROOT, "vendor", "blood"), f"{folder}/vendor/blood")
        with open(os.path.join(licences.ROOT, "app", "package.blood")) as f:
            package = f.read()
        with open(os.path.join(licences.ROOT, "vendor", "wgpu", "licences.json")) as f:
            crates = json.load(f)

        def write(package, crates):
            with open(f"{folder}/app/package.blood", "w") as f:
                f.write(package)
            with open(f"{folder}/vendor/wgpu/licences.json", "w") as f:
                json.dump(crates, f)

        write(package, crates)
        ran = collected(folder, f"{folder}/out")
        text = open(f"{folder}/out/THIRD-PARTY.txt").read() if ran.returncode == 0 else ""
        lacks = [name for name in ("Blood ", "libpq ", "OpenSSL ", "SQLite ", "IBM Plex", *(f"{c['name']} {c['version']}\n" for c in crates)) if name not in text]
        check("PACK-03", "Every library is named with its version", ran.returncode == 0 and not lacks, lacks or ran.stderr)
        check("PACK-03", "The licence texts are there", all(t in text for t in ("Apache License", "PostgreSQL Global Development Group", "SIL OPEN FONT LICENSE", "Permission is hereby granted")))
        write(package, [*crates[:-1], {**crates[-1], "licence": "GPL-3.0"}])
        ran = collected(folder, f"{folder}/bad")
        check("PACK-03", "A licence that is not on the list stops the package", ran.returncode != 0 and crates[-1]["name"] in ran.stderr and not os.path.exists(f"{folder}/bad"), ran.stderr)
        write(package.replace('"sqlite3"]', '"sqlite3", "readline"]'), crates)
        ran = collected(folder, f"{folder}/bad")
        check("PACK-03", "So does a library that nobody named", ran.returncode != 0 and "readline" in ran.stderr, ran.stderr)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

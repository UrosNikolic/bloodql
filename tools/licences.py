"""Puts the name and licence of every library that is inside the app beside it, and stops when one is missing or not allowed.

    tools/licences.py crates SOURCE OUT    the Rust libraries inside wgpu-native, read from its source
    tools/licences.py collect OUT          everything for the package of this system
"""
import hashlib
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Each of these lets anybody use, change and sell the result, as MIT does.
ALLOWED = {"MIT", "MIT-0", "Apache-2.0", "Apache-2.0 WITH LLVM-exception", "BSD-2-Clause", "BSD-3-Clause", "ISC", "Zlib", "0BSD", "BSL-1.0", "CC0-1.0", "Unlicense", "Unicode-3.0", "Unicode-DFS-2016", "PostgreSQL", "OFL-1.1", "blessing"}


def allowed(licence):
    """Whether one of the choices is allowed as a whole. `(MIT OR Apache-2.0) AND Unicode-3.0` needs both sides."""
    words = re.findall(r"\(|\)|[^()\s]+", licence.replace("/", " OR "))

    def either():
        good = both()
        while words and words[0] == "OR":
            words.pop(0)
            good = both() or good
        return good

    def both():
        good = single()
        while words and words[0] == "AND":
            words.pop(0)
            good = single() and good
        return good

    def single():
        if not words:
            return False
        word = words.pop(0)
        if word == "(":
            good = either()
            return bool(words) and words.pop(0) == ")" and good
        if words[:1] == ["WITH"]:
            words.pop(0)
            word += " WITH " + words.pop(0)
        return word in ALLOWED

    good = either()
    return good and not words


def texts(folder):
    """The licence files of a library, the ones for the licence in use and the ones that name its authors."""
    names = sorted(n for n in os.listdir(folder) if re.match(r"(?i)(licen[cs]e|copying|copyright|notice|unlicense)", n) and os.path.isfile(f"{folder}/{n}"))
    out = []
    for name in names:
        with open(f"{folder}/{name}", errors="replace") as f:
            out.append(f.read().strip())
    return out


def crates(source, out):
    said = subprocess.run(["cargo", "metadata", "--format-version", "1", "--locked", "--filter-platform", "x86_64-unknown-linux-gnu"], cwd=source, check=True, capture_output=True, text=True).stdout
    meta = json.loads(said)
    packages = {p["id"]: p for p in meta["packages"]}
    nodes = {n["id"]: n for n in meta["resolve"]["nodes"]}
    seen, wait = set(), [meta["resolve"]["root"]]
    while wait:
        at = wait.pop()
        if at in seen:
            continue
        seen.add(at)
        # What is only there to build or to test does not end up in the app.
        wait += [d["pkg"] for d in nodes[at]["deps"] if any(k["kind"] is None for k in d["dep_kinds"])]
    found = []
    for p in sorted((packages[i] for i in seen), key=lambda p: (p["name"], p["version"])):
        folder = os.path.dirname(p["manifest_path"])
        written = texts(folder) or (texts(source) if folder.startswith(os.path.abspath(source)) else [])
        found.append({"name": p["name"], "version": p["version"], "licence": p["license"] or "", "from": p["repository"] or "", "authors": p["authors"], "texts": written})
    with open(out, "w") as f:
        json.dump(found, f, indent=1)
    print(f"{len(found)} Rust libraries")


def collect(out):
    mac = sys.platform == "darwin"
    with open(os.path.join(ROOT, "bin", "setup")) as f:
        setup = f.read()

    def version(name):
        return re.search(rf"^{name}=(\S+)$", setup, re.M).group(1)

    def text(path):
        with open(os.path.join(ROOT, path), errors="replace") as f:
            return f.read().strip()

    number = version("sqlite")
    parts = [
        {"name": "Blood", "version": version("blood_version"), "licence": "MIT", "from": "https://github.com/anomalyco/blood", "texts": [text("vendor/blood/LICENSE"), text("vendor/blood/THIRD-PARTY-NOTICES.md"), text("vendor/blood/UNICODE-LICENSE.txt")]},
        {"name": "libpq", "version": version("postgres"), "licence": "PostgreSQL", "from": "https://www.postgresql.org", "texts": [text("app/vendor/licences/PostgreSQL")]},
        {"name": "OpenSSL", "version": version("openssl"), "licence": "Apache-2.0", "from": "https://openssl-library.org", "texts": [text("app/vendor/licences/OpenSSL")]},
        {"name": "SQLite", "version": f"{int(number[0])}.{int(number[1:3])}.{int(number[3:5])}", "licence": "blessing", "from": "https://sqlite.org", "texts": ["SQLite is in the public domain, which its licence calls a blessing. The author disclaims copyright to this source code.\nSee https://sqlite.org/copyright.html"]},
        {"name": "IBM Plex", "version": "", "licence": "OFL-1.1", "from": "https://github.com/IBM/plex", "texts": [text("assets/fonts/OFL.txt")]},
    ]
    if not mac:
        parts += json.loads(text("vendor/wgpu/licences.json"))
    # A new library in the link line has to be named above as well.
    linked = set(re.search(r'libs: \[([^\]]*"pq"[^\]]*)\]', text("app/package.blood")).group(1).replace('"', "").replace(" ", "").split(","))
    unknown = linked - {"pq", "pgcommon", "pgport", "ssl", "crypto", "sqlite3"}
    bad = [f"{name} is linked but tools/licences.py does not know it" for name in sorted(unknown)]
    bad += [f"{p['name']} {p['version']} has the licence {p['licence'] or 'none'}, which is not on the list" for p in parts if not allowed(p["licence"])]
    if bad:
        sys.exit("\n".join(bad))
    # Some libraries name their licence without bringing its text along. OpenSSL's is the plain Apache licence.
    apache = next(p for p in parts if p["name"] == "OpenSSL")["texts"]
    for p in parts:
        if not p["texts"] and "Apache-2.0" in p["licence"]:
            p["texts"] = apache
    os.makedirs(out, exist_ok=True)
    shared, names = {}, {}
    for p in parts:
        p["marks"] = []
        for t in p["texts"]:
            key = hashlib.sha256(re.sub(r"\s+", " ", t).encode()).hexdigest()
            if key not in shared:
                shared[key] = t
                names[key] = len(shared)
            p["marks"].append(names[key])
    with open(os.path.join(out, "THIRD-PARTY.txt"), "w") as f:
        f.write("BloodQL is open source under the MIT licence. These libraries and fonts are inside it.\n"
                "The number after each one leads to its licence text below.\n\n")
        for p in parts:
            by = f", by {', '.join(p['authors'])}" if p.get("authors") else ""
            f.write(f"{' '.join(w for w in (p['name'], p['version']) if w)}\n    {p['licence']}{by}\n    {p['from']}\n" + (f"    Text {', '.join(map(str, p['marks']))}\n" if p["marks"] else "") + "\n")
        for key, t in shared.items():
            f.write(f"{'=' * 100}\nText {names[key]}\n{'=' * 100}\n\n{t}\n\n")
    with open(os.path.join(ROOT, "LICENSE")) as f, open(os.path.join(out, "BloodQL.txt"), "w") as g:
        g.write(f.read())
    print(f"{len(parts)} libraries and fonts, {len(shared)} licence texts")


if __name__ == "__main__":
    crates(*sys.argv[2:4]) if sys.argv[1] == "crates" else collect(sys.argv[2])

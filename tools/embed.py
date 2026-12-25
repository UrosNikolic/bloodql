#!/usr/bin/env python3
"""Writes app/engines/helper.h from helper.py and app/helptext.blood from docs/help, so the program carries both.
With --check it only says whether that is still true."""
import os
import sys

HERE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "app", "engines")


def made():
    with open(os.path.join(HERE, "helper.py")) as f:
        lines = f.read().split("\n")
    out = ["// Made from helper.py by tools/embed.py. Change that one.", "static const char helper[] ="]
    for line in lines[:-1] if not lines[-1] else lines:
        # Notes and empty lines need not travel, and a program with a line fewer still says the right line in an error here.
        if not line.strip() or line.strip().startswith("#"):
            continue
        out.append('    "' + line.replace("\\", "\\\\").replace('"', '\\"') + '\\n"')
    return "\n".join(out) + ";\n"


def help_made():
    """The help as Blood, one topic after another in the order of the file names."""
    folder = os.path.join(HERE, "..", "..", "docs", "help")
    out = ["/// Made from docs/help by tools/embed.py. Change those files.", "namespace bloodql.help", ""]
    names = sorted(n for n in os.listdir(folder) if n.endswith(".md"))
    out.append(f"pub const TOPICS: [(str, str); {len(names)}] = [")
    for name in names:
        with open(os.path.join(folder, name)) as f:
            text = f.read().strip().replace("\\", "\\\\").replace('"', '\\"').replace("$", "$$").replace("\n", "\\n")
        out.append(f'    ("{name[:-3].split("-", 1)[1]}", "{text}"),')
    return "\n".join(out + ["]", ""])


if __name__ == "__main__":
    for path, text, source in ((os.path.join(HERE, "helper.h"), made(), "helper.py"), (os.path.join(HERE, "..", "helptext.blood"), help_made(), "docs/help")):
        now = open(path).read() if os.path.exists(path) else ""
        if now == text:
            continue
        if "--check" in sys.argv:
            sys.exit(f"{os.path.relpath(path)} is older than {source}. Run tools/embed.py.")
        with open(path, "w") as f:
            f.write(text)

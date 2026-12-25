#!/usr/bin/env python3
"""Writes app/engines/helper.h from helper.py, so the program carries it. With --check it only says whether that is still true."""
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


if __name__ == "__main__":
    path = os.path.join(HERE, "helper.h")
    now = open(path).read() if os.path.exists(path) else ""
    if now == made():
        sys.exit(0)
    if "--check" in sys.argv:
        sys.exit("app/engines/helper.h is older than helper.py. Run tools/embed.py.")
    with open(path, "w") as f:
        f.write(made())

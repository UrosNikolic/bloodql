#!/usr/bin/env python3
"""Holds docs/COMMANDS.md against the app: every command, every tool and every setting."""
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read(path):
    with open(os.path.join(ROOT, path)) as f:
        return f.read()


def commands(text):
    """The names in `Msg`, without what they carry."""
    at = text.index("pub enum Msg {") + len("pub enum Msg {")
    names, word, deep, fresh = [], "", 0, True
    body = re.sub(r"//[^\n]*", "", text[at:])
    for c in body:
        if deep == 0 and c == "}":
            break
        if c in "({<[":
            deep += 1
        elif c in ")}>]":
            deep -= 1
        elif deep == 0 and c in ",\n":
            fresh = True
        elif deep == 0 and (c.isalnum() or c == "_"):
            if fresh:
                names.append("")
                fresh = False
            names[-1] += c
    return names


def rows(text, title):
    """The lines of the table under a title, without its head."""
    part = text[text.index(f"\n## {title}\n"):]
    part = part[:part.find("\n## ", 5)] if part.find("\n## ", 5) > 0 else part
    return [[cell.strip() for cell in line.strip("|").split("|")] for line in part.split("\n") if line.startswith("| ")][2:]


def main():
    page, found = read("docs/COMMANDS.md"), []
    known = commands(read("app/main.blood"))
    tools = set(re.findall(r'Tool \{ name: "([a-z_]+)"', "".join(read(os.path.relpath(p, ROOT)) for p in glob.glob(os.path.join(ROOT, "app", "agents*.blood")))))
    settings = read("app/settings.blood")
    fields = set(re.findall(r"^    pub ([a-z_]+):", settings[settings.index("pub struct Settings {"):settings.index("pub fn write(")], re.M))
    told = settings[settings.index("pub fn told("):]
    told = set(re.findall(r"(?:^|\\n|\")([a-z_]+) = \$\{", told[:told.index("\n}\n")]))
    written, used = [], set()
    for how, names in rows(page, "With a tool or a setting"):
        written += names.split()
        for one in re.findall(r"`([a-z_]+)`", how):
            if how.startswith("setting"):
                if one not in told:
                    found.append(f"Agents are not told about the setting {one}")
            else:
                used.add(one)
    for title in ("Only for the person at the window", "Only a person may"):
        for _, names in rows(page, title):
            written += names.split()
    found += [f"{one} is a command that docs/COMMANDS.md does not have" for one in known if one not in written]
    found += [f"{one} is in docs/COMMANDS.md and not in the app" for one in sorted(set(written)) if one not in known]
    found += [f"{one} is in docs/COMMANDS.md twice" for one in sorted(set(written)) if written.count(one) > 1]
    found += [f"There is no tool called {one}" for one in sorted(used - tools)]
    found += [f"The tool {one} is not in docs/COMMANDS.md" for one in sorted(tools - used)]
    kept = {one for line in rows(page, "Settings agents are not told") for one in re.findall(r"`([a-z_]+)`", line[0])}
    found += [f"Agents are not told about the setting {one}, and docs/COMMANDS.md does not say why" for one in sorted(fields - told - kept)]
    found += [f"{one} is no setting that agents are not told" for one in sorted(kept - (fields - told))]
    for one in found:
        print(one)
    print(f"{len(known)} commands, {len(tools)} tools and {len(fields)} settings" if not found else f"{len(found)} things to mend")
    return 1 if found or len(known) < 300 or len(tools) < 40 or len(fields) < 30 else 0


if __name__ == "__main__":
    sys.exit(main())

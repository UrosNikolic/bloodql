"""Writes the regression report of a version for everybody to read.

    tools/public_report.py VERSION [REPORT]    from build/regression/report.json into docs/reports/VERSION.md

It has every check with its result and every measurement with its limit. What programs printed stays here, since that
has the folders of this computer in it.
"""

import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def plain(text):
    return re.sub(r"\s+", " ", text.replace("|", "/")).strip()


def main():
    version = sys.argv[1]
    source = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, "build", "regression", "report.json")
    with open(source) as f:
        report = json.load(f)
    results = report["results"]
    count = {state: sum(1 for r in results if r["state"] == state) for state in ("pass", "gap", "FAIL")}
    words = {"pass": "passed", "gap": "known gap", "FAIL": "failed"}
    lines = [f"# BloodQL {version}, every check", "", f"{len({r['scenario'] for r in results})} scenarios with {len(results)} checks ran against commit {report['commit']}. {count['pass']} passed, {count['FAIL']} failed and {count['gap']} are known gaps.", ""]
    lines += ["The scenarios are in [tests/scenarios](../../tests/scenarios), with their steps. The databases are PostgreSQL 14 to 19, MySQL 8.0, 8.4 and 9, ClickHouse 24 and 26, and SQLite. What needs a clean Linux or a Mac runs [on GitHub](https://github.com/UrosNikolic/bloodql/actions) for every version."]
    measured = [r for r in results if "value" in r]
    lines += ["", "## Measured", "", "| What | Measured | Limit |", "| --- | --- | --- |"]
    lines += [f"| {plain(r['name'])} | {r['value']} {r['unit']} | {r['limit']} {r['unit']} |" for r in measured]
    for state in ("FAIL", "gap"):
        those = [r for r in results if r["state"] == state]
        if those:
            lines += ["", f"## {words[state].capitalize()}", ""] + [f"- {r['scenario']}. {plain(r['name'])}" for r in those]
    lines += ["", "## Every check", "", "| Scenario | Check | Result |", "| --- | --- | --- |"]
    lines += [f"| [{r['scenario']}](../../tests/scenarios/{r['scenario']}.md) | {plain(r['name'])} | {words[r['state']]} |" for r in sorted(results, key=lambda r: r["scenario"])]
    text = "\n".join(lines) + "\n"
    # Nothing of this computer or of a person goes along.
    for bad in (os.path.expanduser("~"), "/tmp/", "@gmail"):
        assert bad not in text, f"The report has {bad} in it."
    os.makedirs(os.path.join(ROOT, "docs", "reports"), exist_ok=True)
    with open(os.path.join(ROOT, "docs", "reports", version + ".md"), "w") as f:
        f.write(text)
    print(f"docs/reports/{version}.md, {count['pass']} passed, {count['FAIL']} failed, {count['gap']} known gaps")


if __name__ == "__main__":
    main()

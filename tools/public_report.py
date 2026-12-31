"""Writes the regression report of a version for everybody to read.

    tools/public_report.py VERSION [REPORT [AGAIN COMMIT]]    from build/regression/report.json into docs/reports/VERSION.md
    tools/public_report.py VERSION REPORT AGAIN --alone "WHY"    when only the scenarios in AGAIN ran again, on the same commit

AGAIN is what tools/measure.py wrote on COMMIT, when something was fixed after the complete run. It takes the place of the
checks in the window and the measurements of that run, and the page says so.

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
    also = ""
    if len(sys.argv) > 5 and sys.argv[4] == "--alone":
        with open(sys.argv[3]) as f:
            again = json.load(f)
        ran = {r["scenario"] for r in again if r["state"] in ("pass", "gap")} - {r["scenario"] for r in again if r["state"] == "FAIL"}
        # A check that stopped early stands under RUN-01 as well, beside each of its own scenarios.
        lost = [r for r in results if r["state"] == "FAIL" and not (r["scenario"] == "RUN-01" and "stopped early" in r["name"])]
        missing = sorted({r["scenario"] for r in lost} - ran)
        assert not missing, f"{', '.join(missing)} failed and did not pass by itself."
        alone = {r["scenario"] for r in lost}
        again = [{**r, "alone": True} for r in again if r["scenario"] in alone]
        names = {(r["scenario"], r["name"]) for r in again}
        results = [r for r in results if r["state"] != "FAIL" and (r["scenario"], r["name"]) not in names] + again
        one = len(alone) == 1
        also = f" {len(alone)} scenario{'' if one else 's'} did not pass in the complete run and passed outside of it on the same commit, since {sys.argv[5]}. {'It is' if one else 'They are'} listed below."
    elif len(sys.argv) > 4:
        with open(sys.argv[3]) as f:
            again = json.load(f)
        measured = {(r["scenario"], r["name"]) for r in again}
        first = {r["scenario"] for r in results if r["state"] == "FAIL"}
        fixed = sorted(first - {r["scenario"] for r in again if r["state"] == "FAIL"} - {r["scenario"] for r in results if r["state"] == "FAIL" and (r["scenario"], r["name"]) not in measured})
        results = [r for r in results if (r["scenario"], r["name"]) not in measured] + again
        also = f" Everything in the window and every measurement ran once more against {sys.argv[4]}, the version that went out" + (f", since {', '.join(fixed)} had failed." if fixed else ".")
    count = {state: sum(1 for r in results if r["state"] == state) for state in ("pass", "gap", "FAIL")}
    words = {"pass": "passed", "gap": "known gap", "FAIL": "failed"}
    lines = [f"# BloodQL {version}, every check", "", f"{len({r['scenario'] for r in results})} scenarios with {len(results)} checks ran against commit {report['commit']}. {count['pass']} passed, {count['FAIL']} failed and {count['gap']} {'is a known gap' if count['gap'] == 1 else 'are known gaps'}.{also}", ""]
    lines += ["The scenarios are in [tests/scenarios](../../tests/scenarios), with their steps. The databases are PostgreSQL 9.4 to 19, MySQL 8.0, 8.4 and 9, MariaDB 10.6, 10.11, 11.4, 11.8 and 13.1, SQL Server 2019, 2022 and 2025, ClickHouse 24 and 26, Trino 484, DuckDB 2.0.1, SQLite, Cloudflare D1 and Convex, on this computer and in its cloud. What needs a clean Linux or a Mac runs [on GitHub](https://github.com/UrosNikolic/bloodql/actions) for every version."]
    measured = [r for r in results if "value" in r]
    lines += ["", "## Measured", "", "| What | Measured | Limit |", "| --- | --- | --- |"]
    lines += [f"| {plain(r['name'])} | {round(r['value'], 1):g} {r['unit']} | {r['limit']} {r['unit']} |" for r in measured]
    for state in ("FAIL", "gap"):
        those = [r for r in results if r["state"] == state]
        if those:
            lines += ["", f"## {words[state].capitalize()}", ""] + [f"- {r['scenario']}. {plain(r['name'])}" for r in those]
    twice = [r for r in results if r["state"] == "pass" and r.get("second")]
    if twice:
        lines += ["", "## Passed on a second try", "", "These failed while everything ran at once, and passed by themselves right after.", ""] + [f"- {r['scenario']}. {plain(r['name'])}" for r in twice]
    single = [r for r in results if r.get("alone")]
    if single:
        lines += ["", "## Passed by themselves", "", "These scenarios failed in the complete run, so their checks ran again outside of it, at most three at a time.", ""] + [f"- {r['scenario']}. {plain(r['name'])}" for r in single]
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

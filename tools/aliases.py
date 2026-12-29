#!/usr/bin/env python3
"""Holds the short names that suggested tables get against the databases themselves.

    tools/aliases.py [NAME...]    pg19, my9, ch26, ms25 and so on, or sqlite

Every word that a database knows is tried as the other name of a table. One that is refused has to be a word that
app/complete.blood never gives, or somebody takes `data_objects do` from the list and gets a syntax error.
"""
import os
import re
import sqlite3
import sys

import lab

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# How many letters a short name has at most, as in app/complete.blood.
LONGEST = 5
# How each kind is called in the app.
KINDS = {"pg": "POSTGRES", "my": "MYSQL", "ch": "CLICKHOUSE", "ms": "SQL_SERVER", "sq": "SQLITE"}
# SQL Server and SQLite do not list their words. These are the reserved ones of SQL Server that nobody else has.
MORE = "backup browse bulk checkpoint clustered compute containstable contains dbcc deny disk distributed dump errlvl exec file fillfactor freetext freetexttable holdlock identitycol kill lineno load national nocheck nonclustered off offsets opendatasource openquery openrowset openxml percent pivot plan print proc raiserror readtext reconfigure replication restore rowguidcol rule save securityaudit setuser shutdown statistics textsize top tran tsequal unpivot updatetext use user waitfor within writetext glob isnull notnull rowid autoincrement".split()

# What can follow the short name, for the words that only one kind of database has there.
BEHIND = {
    "pg": ["window w as (partition by o.x)", "natural join one_row p", "full join one_row p on true", "limit 1", "offset 1", "union all select 1 from one_row o", "except select 1 from one_row o", "intersect select 1 from one_row o", "group by o.x", "having true"],
    "my": ["straight_join (select 1 as y) p", "left join (select 1 as y) p on true", "natural join (select 1 as x) p", "limit 1"],
    "ch": ["final", "prewhere o.x = 1", "array join [1, 2] as p", "global any left join (select 1 as x) p using (x)", "asof join (select 1 as x, 1 as y) p on o.x = p.x and o.y >= p.y", "left semi join (select 1 as x) p on o.x = p.x", "left anti join (select 1 as x) p on o.x = p.x", "all inner join (select 1 as x) p on o.x = p.x"],
    "ms": ["cross join one_row p", "outer apply (select 1 as y) p", "full join one_row p on p.x = o.x", "order by o.x offset 0 rows"],
    "sq": ["natural join orders p", "left join orders p using (x)", "limit 1", "union select 1 from orders o"],
}


def words_in(path, name):
    with open(os.path.join(ROOT, path)) as f:
        return set(re.search(rf"const {name}: str = \"([^\"]*)\"", f.read()).group(1).split())


def refused(name, words):
    """The words that this database does not take as the other name of a table."""
    if name == "sqlite":
        out = set()
        with sqlite3.connect(":memory:") as db:
            db.execute("create table orders (x integer)")
            for word in words:
                try:
                    db.execute(f"select 1 from orders {word} where {word}.x = 1")
                except sqlite3.OperationalError:
                    out.add(word)
        return out
    # A word that works answers with itself, so whatever is missing was refused. The name has to be used as well, or SQL Server
    # takes `from one_row shutdown` for two statements and does both.
    lines = [f"select '{word}' from one_row {word} where {word}.x = 1;" for word in sorted(words)]
    if name.startswith("pg"):
        said = lab.psql(name, "-tA", input="create temp table one_row as select 1 as x;\n" + "\n".join(lines), check=False)
    elif name.startswith("my"):
        said = lab.mysql(name, "--force", "-N", input="create temporary table one_row as select 1 as x;\n" + "\n".join(lines), check=False)
    elif name.startswith("ch"):
        said = lab.clickhouse(name, "--multiquery", "--ignore-error", input="\n".join(line.replace("one_row", "(select 1 as x)") for line in lines), check=False)
    else:
        # A script ends with its first mistake, so each one runs by itself.
        said = lab.sqlserver(name, input="set nocount on; select 1 as x into #one_row;\n" + "\n".join("begin try exec('" + line.replace("'", "''").replace("one_row", "#one_row") + "') end try begin catch end catch" for line in lines), check=False)
    fine = {line.strip() for line in said.stdout.splitlines()}
    assert "orders_o" in fine, f"{name} did not answer. {said.stderr[-300:]}"
    return words - fine


def forms(name):
    """What the database says against the short name in front of another part of a statement."""
    out = []
    for behind in BEHIND[name[:2]]:
        if name == "sqlite":
            with sqlite3.connect(":memory:") as db:
                db.execute("create table orders (x integer)")
                try:
                    db.execute(f"select 1 from orders o {behind}")
                except sqlite3.OperationalError as e:
                    out.append(f"{behind}, {e}")
            continue
        sql = f"select 1 from one_row o {behind}"
        if name.startswith("pg"):
            done = lab.psql(name, "-v", "ON_ERROR_STOP=1", "-tA", input=f"create temp table one_row as select 1 as x;\n{sql};", check=False)
        elif name.startswith("my"):
            done = lab.mysql(name, input=f"create temporary table one_row as select 1 as x;\n{sql};", check=False)
        elif name.startswith("ch"):
            done = lab.clickhouse(name, "--multiquery", input=f"create temporary table one_row (x UInt8, y UInt8) engine = ReplacingMergeTree order by x;\n{sql};", check=False)
        else:
            done = lab.sqlserver(name, input=f"select 1 as x into #one_row;\n{sql.replace('one_row', '#one_row')};", check=False)
        if done.returncode:
            out.append(f"{behind}, {(done.stderr + done.stdout).strip()[:200]}")
    return out


def main():
    names = sys.argv[1:] or ["pg14", "pg19", "my80", "my9", "ch24", "ch26", "ms19", "ms25", "sqlite"]
    every = words_in("app/editor.blood", "KEYWORDS") | words_in("app/complete.blood", "KEPT") | set(MORE) | {"orders_o"}
    for kind in KINDS.values():
        every |= words_in("app/editor.blood", f"FOR_{kind}")
    for name in names:
        if name.startswith("pg"):
            every |= set(lab.psql(name, "-tAc", "select word from pg_get_keywords()").stdout.split())
        if name.startswith("my"):
            every |= {word.lower() for word in lab.mysql(name, "-Ne", "select word from information_schema.keywords").stdout.split()}
    every = {word for word in every if re.fullmatch("[a-z]+", word) or word == "orders_o"}
    wrong = False
    for name in names:
        known = words_in("app/editor.blood", "KEYWORDS") | words_in("app/complete.blood", "KEPT") | words_in("app/editor.blood", f"FOR_{KINDS[name[:2]]}")
        lost = sorted(word for word in refused(name, every) - known if len(word) <= LONGEST)
        wrong = wrong or bool(lost)
        print(f"{'FAIL' if lost else 'pass'}  COMPLETE-14  {name} takes every short name, out of {len(every)} words{', but not ' + ' '.join(lost) if lost else ''}")
        told = forms(name)
        wrong = wrong or bool(told)
        print(f"{'FAIL' if told else 'pass'}  COMPLETE-14  {name} takes a short name in front of {len(BEHIND[name[:2]])} other parts{'. ' + '. '.join(told) if told else ''}")
    sys.exit(wrong)


if __name__ == "__main__":
    main()

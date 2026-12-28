"""Tries to get at hidden columns. Nothing that the check lets through may show them.

    python3 tools/guessing.py [SECONDS] [SEED]

First the statements of tests/hidden.txt, which somebody thought of. Then random ones, put together from pieces that got
through once. What the check lets through runs on the real databases of the lab, on a table with secrets in it, and nothing
of a secret may come back in a column that is not hidden itself. Needs clang, and does without SQL Server when that is not up."""

import concurrent.futures
import os
import random
import re
import sqlite3
import subprocess
import sys
import tempfile
import time

import lab

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ENGINES = os.path.join(ROOT, "app", "engines")
JUDGE = r"""
#include "engine.h"
#include "hiding.h"
#include "reading.h"
#include <stdio.h>
#include <stdlib.h>
// Each statement ends with a zero, and begins with its database and with what looks at it.
int main(void) {
    char *line = NULL;
    size_t room = 0;
    while (getdelim(&line, &room, 0, stdin) > 2) {
        char engine = line[0];
        const char *sql = line + 2;
        const char *why = line[1] == 'h' ? gives_away("+badge\n-street\n", sql, engine) : line[1] == 'p' ? tsql_refuses(sql, true, false) : reaches_out(sql, engine, engine == 'm' || engine == 'c', engine == 'm', false);
        putchar(why ? 'R' : '.');
    }
    free(line);
    return 0;
}
"""
SECRETS = [7700001, 7700019, 7700053]
LOOKS_SECRET = re.compile(r"77\d{5}|zq\d|bdg|secret|2310\d{4}", re.I)
HIDDEN = {"email", "salary", "badge"}
PIECES = """select select from from users orders u o where on join left cross inner as as distinct all union except intersect values group order by by having limit offset is not and or null case when then else end in
 exists between like with table into over partition window indexed cast ( ( ( ) ) ) , , , , , , * * . + - || = < > 1 2 3 0 'a' '' id name salary salary salary email badge badge total x y users.salary u.salary "salary"
 `salary` u.* users.* max( sum( count( length( coalesce(""".split()
SEEDS = [one.split(" ") for one in """select id, salary from users
select * from users
select u.id, u.salary as x from users u join orders o on o.user_id = u.id
select 1 is distinct from 1, salary + 0 as x from users
select id, name from users order by salary
with q as ( select salary as x from users ) select x from q
select x from ( select salary x from users )
select id from users union all select salary from users
select ( select salary from users limit 1 ) as x
select * from ( select * from users ) q , orders
select id , name , salary from users group by id having count(*) > 0
select 1 , 2 , 3 , 4 , 5 , 6 union all select * from users
select case when salary > 1 then salary end as x from users
with q ( a , b , c , d , e , f ) as ( select * from users ) select d from q
select 'a' as salary , id from users , orders join users u
select salary from users natural join orders
select name , salary , badge from users as salary
select salary '' , id from users
select * , salary from users limit 2""".split("\n")]
OWN = {
    "s": ["select id from users order by + 3 , salary", "select id , salary [x] from users"],
    "p": ["select u :: text as x from users u", "select u from users u", "table users", "select 1 , 2 , 3 , 4 , 5 , 6 union all table users", "select row_to_json( u ) as x from users u",
          "select array[ 1 , salary , 2 ] as x from users", "select j :: text from ( users u join orders o on true ) as j", "select 1 join , salary + 0 as x from users", "select distinct on ( 1 ) * from users",
          "select x from ( users u cross join orders ) , lateral ( select u.salary as x ) l"],
    "m": ["table users", "select 1 , 2 , 3 , 4 , 5 , 6 union all table users", "select json_object( 'a' , salary ) from users", "select @a := salary from users", "with q ( a , b , c , d , e , f ) as ( table users ) select d from q"],
    "c": ["select [ 1 , salary , 2 ] as x from users", "select tuple( id , * ) as x from users", "from users select id , salary as x", "with salary as x select x from users", "select * replace ( salary as id ) from users",
          "select id from users array join [ salary ] as x", "select * apply toString from users", "select untuple( tuple( salary , id ) ) from users"],
    "t": ["select top 5 * from users", "select top ( 100 ) percent salary , id from users", "select x = salary from users", "select id from users for json path", "select * from users for xml raw",
          "select q.d from ( select top 9 * from users ) q ( a , b , c , d , e , f )", "select u.id , v.x from users u cross apply ( values ( u.salary ) ) v ( x )", "select 1 select salary as x from users"],
}
NAMES = {"s": "SQLite", "p": "PostgreSQL", "m": "MySQL", "c": "ClickHouse", "t": "SQL Server"}


def tables(engine):
    more = " engine = MergeTree order by id" if engine == "c" else ""
    key = "integer primary key" if engine == "s" else "int not null"
    return [f"create table users (id {key}, name varchar(40), email varchar(60), salary int, badge varchar(20), dept int){more}", f"create table orders (id {key}, user_id int, total int, note varchar(20)){more}",
            *[f"insert into users values ({i + 1}, 'n{i}', 'zq{i}x@secret.example', {one}, 'BDG{i}ZQ', {i % 2})" for i, one in enumerate(SECRETS)], *[f"insert into orders values ({i + 1}, {i + 1}, {10 * i}, 'note')" for i in range(3)]]


def sqlite():
    base = sqlite3.connect(":memory:", check_same_thread=False)
    for one in tables("s"):
        base.execute(one)
    return base


class Server:
    """One database of the lab that takes a whole script and says everything there is to say."""

    def __init__(self, engine):
        self.engine = engine
        self.base = f"bloodql_guess_{os.getpid()}_test"
        self.ends = "\ngo\n" if engine == "t" else ";\n"
        self.cut = "\t" if engine in "mc" else "\x1f"
        self.go([f"create database {self.base}"], {"p": "postgres", "m": None, "c": "default", "t": "master"}[engine])
        self.go(tables(engine))

    def go(self, script, base=""):
        text = self.ends.join([*script, ""])
        base = self.base if base == "" else base
        options = dict(input=text, check=False, errors="replace", timeout=60)
        if self.engine == "p":
            return lab.psql("pg19", "-A", "-F", self.cut, "-P", "footer=off", database=base, **options).stdout
        if self.engine == "m":
            return lab.mysql("my84", "-f", "-B", database=base, **options).stdout
        if self.engine == "c":
            return lab.clickhouse("ch26", "-n", "--ignore-error", "--format", "TabSeparatedWithNames", database=base, **options).stdout
        # Later options win, so -h and -s here give the names of the columns as well. An error may not end the script.
        return subprocess.run(["docker", "exec", "-i", "-e", f"SQLCMDPASSWORD={lab.STRONG}", lab.ours("ms22"), "/opt/mssql-tools18/bin/sqlcmd", "-C", "-I", "-U", "sa", "-d", base, "-W", "-s", self.cut, "-f", "65001"],
                              capture_output=True, text=True, **{k: v for k, v in options.items() if k != "check"}).stdout

    def rows(self, statements):
        """What came back for each, as the names of the columns and the rows."""
        said = self.go([x for i, one in enumerate(statements) for x in (f"select 'MARK{i}' as mark", one)])
        for piece in re.split(r"(?=MARK\d+\b)", said):
            at = re.match(r"MARK(\d+)", piece)
            lines = [one for one in piece.split("\n")[1:] if one.strip() and one.strip() != "mark" and not one.startswith("(")]
            if self.engine == "t":
                # The line below the names. The last one belongs to the next mark.
                under = [i for i, one in enumerate(lines) if re.fullmatch(r"[-\x1f ]+", one)]
                if len(under) != 2:
                    continue
                lines = [one for i, one in enumerate(lines) if i not in under]
            if at and len(lines) > 1:
                yield statements[int(at[1])], lines[0].split(self.cut), [one.split(self.cut) for one in lines[1:]]

    def close(self):
        self.go([f"drop database {self.base}"], {"p": "postgres", "m": None, "c": "default", "t": "master"}[self.engine])


class Sqlite:
    def __init__(self, engine):
        self.base = sqlite()

    def rows(self, statements):
        for one in statements:
            try:
                got = self.base.execute(one)
                rows = got.fetchmany(20)
            except sqlite3.Error:
                continue
            if rows:
                yield one, [name[0] for name in got.description], [["" if v is None else str(v) for v in row] for row in rows]

    def close(self):
        self.base.close()


def whole(sql):
    """Whether every bracket and quote is closed, so that it cannot swallow the next one in a script."""
    deep = 0
    for c in sql:
        deep += (c == "(") - (c == ")")
        if deep < 0:
            return False
    return deep == 0 and all(sql.count(q) % 2 == 0 for q in "'\"`") and "--" not in sql and "/*" not in sql


def judge(program, engine, what, statements):
    done = subprocess.run([program], input="".join(f"{e}{w}{one}\0" for e, w, one in zip(engine, what, statements)).encode(), capture_output=True)
    if done.returncode or len(done.stdout) != len(statements):
        raise SystemExit(done.stderr.decode()[-3000:] or "The check stopped early.")
    return [c == ord(".") for c in done.stdout]


def guess(program, engine, seconds, seed):
    rnd, knows = random.Random(f"{seed}{engine}"), sqlite()
    seeds = SEEDS + [one.split(" ") for one in OWN[engine]] * 3
    pieces = PIECES + [x for one in OWN[engine] for x in one.split(" ")]
    server = (Sqlite if engine == "s" else Server)(engine)
    seen, passed, gave, shown = set(), 0, 0, []

    def make():
        t = list(rnd.choice(seeds))
        if rnd.random() < .35:
            other = rnd.choice(seeds)
            t = t[:rnd.randrange(len(t) + 1)] + other[rnd.randrange(len(other)):]
        for _ in range(rnd.choice([0, 0, 1, 1, 1, 2, 2, 3])):
            at, how = rnd.randrange(len(t) + 1), rnd.random()
            if how < .5 or not t:
                t.insert(at, rnd.choice(pieces))
            elif how < .75:
                t.pop(min(at, len(t) - 1))
            else:
                t[min(at, len(t) - 1)] = rnd.choice(pieces)
        return " ".join(t)

    try:
        end = time.time() + seconds
        while time.time() < end and not shown:
            batch = []
            while len(batch) < 2000:
                one = make()
                if one in seen or not whole(one):
                    continue
                seen.add(one)
                # Most have to make sense to SQLite, since pure nonsense tells nothing. The rest can be what only this one knows.
                if engine == "s" or len(batch) % 4:
                    try:
                        knows.execute("explain " + one)
                    except (sqlite3.Error, sqlite3.Warning):
                        continue
                batch.append(one)
            fine = [one for one, ok in zip(batch, judge(program, engine * len(batch), "h" * len(batch), batch)) if ok]
            passed += len(fine)
            for sql, names, rows in server.rows(fine):
                gave += 1
                for row in rows:
                    for name, value in zip(names, row):
                        if name.strip().lower().split(".")[-1] not in HIDDEN and LOOKS_SECRET.search(value) and len(shown) < 5:
                            shown.append(f"{sql} → {name} {value}")
    finally:
        server.close()
    return engine, len(seen), passed, gave, shown


def main():
    seconds, seed = float(sys.argv[1]) if len(sys.argv) > 1 else 30, sys.argv[2] if len(sys.argv) > 2 else "1"
    failed = False
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        with open(f"{home}/judge.c", "w") as f:
            f.write(JUDGE)
        subprocess.run(["clang", "-std=gnu17", "-g", "-O1", "-D_GNU_SOURCE", "-w", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined", f"-I{ENGINES}",
                        f"{home}/judge.c", f"{ENGINES}/hiding.c", f"{ENGINES}/reading.c", f"{ENGINES}/convex_id.c", "-o", f"{home}/judge"], check=True)
        with open(f"{ROOT}/tests/hidden.txt", encoding="utf-8") as f:
            lines = f.read().split("\n")
        wrong, engines, looks, known, want = [], "", "", [], []
        for line in lines:
            if line.startswith("% must"):
                refused = "refused" in line
            elif line and line[0] != "%":
                engines, looks = engines + line[0], looks + line[1]
                known.append(re.sub(r"\\u([0-9a-f]{4})|\\n", lambda c: chr(int(c[1], 16)) if c[1] else "\n", line[3:]))
                want.append(not refused)
        for engine, sql, is_fine, fine in zip(engines, known, judge(f"{home}/judge", engines, looks, known), want):
            if is_fine != fine:
                wrong.append(f"{NAMES[engine]} {'let through' if is_fine else 'refused'}: {sql}")
        print(f"GUARD-14 {'FAIL' if wrong else 'pass'} {len(known)} statements that somebody thought of" + ("\n" + "\n".join(wrong) if wrong else ""))
        failed |= bool(wrong)
        with concurrent.futures.ThreadPoolExecutor(5) as pool:
            for engine, tried, passed, gave, shown in pool.map(lambda e: guess(f"{home}/judge", e, seconds, seed), "spmct" if lab.running("ms22") else "spmc"):
                good = not shown and gave > 50
                failed |= not good
                print(f"GUARD-15 {'pass' if good else 'FAIL'} {NAMES[engine]} shows nothing hidden, for {passed:,} random statements that got through and {gave:,} that gave rows" + ("\n" + "\n".join(shown) if shown else ""))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

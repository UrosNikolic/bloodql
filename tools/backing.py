"""Backs up every kind of database through the program itself, brings it back and compares what came out."""
import glob
import os
import re
import sqlite3
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import arriving
import files
import lab

D = "backing_lab"
OWNER = "backing_owner"


def newest():
    """The newest PostgreSQL of the lab that the pg_dump of this computer can read."""
    if lab.PG != "pg19":
        return lab.PG
    have = int(re.search(r"(\d+)", subprocess.run(["pg_dump", "--version"], capture_output=True, text=True).stdout).group(1))
    return f"pg{max(n for n in (14, 15, 16, 17, 18, 19) if n <= have)}"


def sql(name, text, database=""):
    """Sends SQL to a server of the lab through its own client."""
    if name.startswith("pg"):
        ask = ["psql", "-XqAt", "-v", "ON_ERROR_STOP=1", "-U", "postgres", "-d", database or "postgres"]
        text = lab.words(text, name)
    elif name.startswith(("my", "ma")):
        text = lab.my_words(text)
        ask = [lab.MY_CLIENT, "-N", "-uroot", f"-p{lab.PASSWORD}", "--default-character-set=utf8mb4", *([database] if database else [])]
    else:
        ask = ["clickhouse", "client", "--password", lab.PASSWORD, "--multiquery"]
    done = subprocess.run(["docker", "exec", "-i", lab.ours(name), *ask], input=text, capture_output=True, text=True)
    if done.returncode:
        raise RuntimeError(f"{name}: {done.stderr[-600:]}")
    return done.stdout


PG = f"""
create role {OWNER};
create database {D};
\\connect {D}
create type mood as enum ('sad', 'Zoë''s');
create table people (id bigint generated always as identity primary key, name text not null, how mood default 'sad', raw bytea, info jsonb, tags text[]);
create table "Odd ""one" (id int primary key, person bigint references people, note text check (note <> 'no'));
insert into people (name, how, raw, info, tags) select 'name ' || i || E'\\n\\\\tab\\t', case when i % 3 = 0 then 'Zoë''s'::mood end, decode(lpad(to_hex(i), 8, '0'), 'hex'), jsonb_build_object('n', i), array['a,b', null, i::text] from generate_series(1, 20000) i;
insert into "Odd ""one" select i, i, 'it''s; ' || i from generate_series(1, 500) i;
create index people_name on people (lower(name));
create view grown as select id, name from people where id > 100;
create function double(n int) returns int language sql as $$ select n * 2; $$;
alter table people owner to {OWNER};
grant select on "Odd ""one" to {OWNER};
"""
PG_SUM = """select count(*), md5(string_agg(p::text, '|' order by id)) from people p; select count(*), md5(string_agg(o::text, '|' order by id)) from "Odd ""one" o; select double(4), (select count(*) from grown), (select count(*) from pg_indexes where indexname = 'people_name');"""
MY = f"""
create database {D};
use {D};
create table people (id bigint primary key auto_increment, name varchar(200) not null, raw blob, info json, at datetime(6)) character set utf8mb4;
create table `Odd ``one` (id int primary key, person bigint, note text, foreign key (person) references people (id));
insert into people (name, raw, info, at) with recursive g (i) as (select 1 union all select i + 1 from g where i < 900) select concat('naïve 日 \\'', a.i, '-', b.i), unhex(lpad(hex(a.i), 8, '0')), json_object('n', a.i), '2026-01-02 03:04:05.678901' from g a join (select 1 i union select 2 union select 3) b;
insert into `Odd ``one` select id, id, 'it''s; --' from people limit 300;
create view grown as select id, name from people where id > 100;
delimiter //
create trigger people_new before insert on people for each row begin set new.name = concat(new.name, ';'); end//
create procedure twice(n int) begin select n * 2; end//
delimiter ;
"""
MY_SUM = """select count(*), sum(crc32(concat_ws('|', id, name, hex(raw), info, at))) from people; select count(*), sum(crc32(concat_ws('|', id, person, note))) from `Odd ``one`; select count(*) from grown; select (select count(*) from information_schema.triggers where trigger_schema = database()), (select count(*) from information_schema.routines where routine_schema = database());"""
CH = f"""
create database {D};
create table {D}.events (id UInt64, name String, tags Array(String), price Decimal(18, 4)) engine = MergeTree order by id;
insert into {D}.events select number, concat('naïve ', toString(number)), [toString(number), 'b'], number / 3 from numbers(50000);
create view {D}.few as select * from {D}.events where id < 10;
"""


def ch_sum(name):
    return f"select count(), sum(cityHash64(id, name, tags, price)) from {name}.events; select count() from {name}.few;"


def left(server, kind):
    ask = {"pg": "select datname from pg_database", "my": "show databases", "ch": "show databases"}[kind]
    return {one for one in sql(server, ask).split() if one.startswith(D)}


def clean(pg):
    for server in (pg, "pg19"):
        for one in left(server, "pg"):
            sql(server, f"drop database {one} with (force)")
        sql(server, f"drop role if exists {OWNER}")
    for one in left(lab.MY, "my"):
        sql(lab.MY, f"drop database {one}")
    for one in left("ch26", "ch"):
        sql("ch26", f"drop database {one} sync")


def settle(home, pg):
    env = arriving.settle(home)
    tools = f"{home}/mysql tools"
    os.mkdir(tools)
    # Few computers have the client of MySQL or MariaDB, so its program comes out of the lab's own server.
    subprocess.run(["docker", "cp", "-q", f"{lab.ours(lab.MY)}:/usr/bin/{'mariadb-dump' if lab.MY_CLIENT == 'mariadb' else 'mysqldump'}", tools], check=True, capture_output=True)
    with open(f"{home}/config/connections.toml", "w") as f:
        for name, engine, port, user, base in (("pg", "postgres", 56400 + int(pg[2:]) if lab.PG == "pg19" else lab.PG_PORT, "postgres", D), ("pg19", "postgres", 56419, "postgres", "shop"), ("my", "mysql", lab.MY_PORT, "root", D), ("ch", "clickhouse", 56426, "default", D)):
            f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "{engine}"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\nhost = "127.0.0.1"\nport = "{port}"\ndatabase = "{base}"\nuser = "{user}"\nencryption = "off"\n')
        for name, changes in (("lite", "ask"), ("shut", "never")):
            f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "sqlite"\nlabel = "local"\nchanges = "{changes}"\nagents = "ask"\nfile = "{home}/lab.db"\n')
    with open(f"{home}/config/settings.toml", "w") as f:
        f.write(f'backup_tools = "{tools}"\n')
    return env


def main():
    pg = newest()
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = settle(home, pg)
        person = arriving.Person(f"{home}/config")
        agent = files.Agent(env)
        said = []

        def ask(tool, on, **more):
            if tool == "restore_backup":
                more.setdefault("reason", "A test")
            good, text = agent.tool(tool, connection=on, **more)
            said.append(f"{tool} {on} {more}: {good} {text}")
            # Something that worked never speaks of what failed.
            return good and " failed" not in text, text

        def saved(text):
            return re.search(r", (?:on the server )?as (.+)$", text).group(1)

        def check(name, title, good):
            files.check(name, title, good, "\n".join(said[-8:]))
            said.clear()

        try:
            clean(pg)
            postgres(pg, ask, saved, check, home)
            mysql(ask, saved, check, home)
            clickhouse(ask, saved, check)
            lite(ask, saved, check, home)
            refusals(pg, ask, saved, check, person, home)
        finally:
            agent.run.stdin.close()
            agent.run.wait(20)
            clean(pg)
    return 1 if files.failed else 0


def postgres(pg, ask, saved, check, home):
    sql(pg, PG)
    want = sql(pg, PG_SUM, D)
    good = True
    for form in ("compressed", "sql"):
        done, text = ask("back_up", "pg", format=form, name=f"Of {form}")
        path = saved(text) if done else ""
        fine, told = ask("restore_backup", "pg", backup=path, into=f"{D}_{form}")
        good = good and done and fine and os.stat(path).st_mode & 0o777 == 0o600 and sql(pg, PG_SUM, f"{D}_{form}") == want
        owner = sql(pg, "select tableowner from pg_tables where tablename = 'people'", f"{D}_{form}").strip()
        good = good and owner == OWNER
    check("BACKUP-07", "PostgreSQL there and back", good)

    # A newer server that lacks the owner, with an archive its own pg_restore was not made for.
    archive = glob.glob(f"{home}/**/Of compressed*.dump", recursive=True)[0]
    good, text = ask("restore_backup", "pg19", backup=archive, into=f"{D}_newer")
    check("BACKUP-08", "Onto a server without its owners", good and sql("pg19", PG_SUM, f"{D}_newer") == want)

    sql(pg, "delete from \"Odd \"\"one\"; update people set name = 'gone'; create table newer (a int)", f"{D}_compressed")
    good, text = ask("restore_backup", "pg", backup=archive, into=f"{D}_compressed")
    kept = sql(pg, "select count(*) from pg_tables where tablename = 'newer'", f"{D}_compressed").strip()
    check("BACKUP-09", "Over a database that is there", good and sql(pg, PG_SUM, f"{D}_compressed") == want and kept == "1")

    good, text = ask("back_up", "pg", what="structure", name="Bare")
    fine, _ = ask("restore_backup", "pg", backup=saved(text), into=f"{D}_bare")
    check("BACKUP-10", "Only the structure", good and fine and sql(pg, "select count(*) from people", f"{D}_bare").strip() == "0" and sql(pg, "select double(4)", f"{D}_bare").strip() == "8")


def mysql(ask, saved, check, home):
    sql(lab.MY, MY)
    want = sql(lab.MY, MY_SUM, D)
    good, text = ask("back_up", "my")
    path = saved(text) if good else ""
    fine, _ = ask("restore_backup", "my", backup=path)
    same = fine and sql(lab.MY, MY_SUM, f"{D}_restored") == want
    if same:
        sql(lab.MY, "delete from `Odd ``one`; delete from people limit 10", f"{D}_restored")
    again, _ = ask("restore_backup", "my", backup=path, into=f"{D}_restored")
    check("BACKUP-11", "MySQL there and back", good and same and again and sql(lab.MY, MY_SUM, f"{D}_restored") == want)
    if lab.MY_CLIENT == "mariadb":
        maria(ask, saved, check)


# What only MariaDB has. Its packages need the words of Oracle before 11.4, and rows of the past come back from 10.11 on.
MARIA = """
create table prices (id int primary key, price decimal(10, 2), size inet6, place point not null, spatial index (place)) with system versioning;
insert into prices values (1, 10, '::1', point(1, 2)), (2, 20, null, point(3, 4)), (3, 30, '::3', point(5, 6));
update prices set price = 11 where id = 1; delete from prices where id = 2;
create table stays (room int, since date, until date, period for stay (since, until), unique (room, stay without overlaps));
insert into stays values (1, '2026-01-01', '2026-02-01'), (1, '2026-02-01', '2026-03-01');
create sequence tickets start with 500 increment by 5 nocache;
select nextval(tickets);
set sql_mode = 'ORACLE';
delimiter //
create package tools as function twice(n int) return int; end//
create package body tools as function twice(n int) return int as begin return n * 2; end; end//
delimiter ;
set sql_mode = default;
"""
MARIA_SUM = """select id, price, size, st_astext(place) from prices order by id; select count(*), min(room) from stays; select nextval(tickets); set sql_mode = 'ORACLE'; select tools.twice(21); set sql_mode = default; select table_name, table_type from information_schema.tables where table_schema = database() order by 1; select routine_name, routine_type from information_schema.routines where routine_schema = database() order by 1, 2;"""


def maria(ask, saved, check):
    sql(lab.MY, MARIA, D)
    past = "select id, price, row_start, row_end from prices for system_time all order by row_start, id"
    want, was = sql(lab.MY, MARIA_SUM, D), sql(lab.MY, past, D)
    good, text = ask("back_up", "my")
    fine, why = ask("restore_backup", "my", backup=saved(text), into=f"{D}_own") if good else (False, text)
    got = sql(lab.MY, MARIA_SUM.replace("(tickets)", "(tickets) - 5"), f"{D}_own") if fine else why
    now = sql(lab.MY, past, f"{D}_own") if fine else ""
    keeps = lab.MY not in ("ma106",)
    if not (good and fine and got == want and (now == was) == keeps):
        print("MARIA-09", good, fine, "\nwant", want, "\ngot", got, "\nwas", was, "\nnow", now)
    check("MARIA-09", "Sequences, packages, periods and the rows of the past come back", good and fine and got == want and (now == was) == keeps)


def clickhouse(ask, saved, check):
    sql("ch26", CH)
    good, text = ask("back_up", "ch", name=f"backing {time.time_ns()}")
    name = saved(text) if good else ""
    listed = name in ask("list_backups", "ch")[1]
    fine, _ = ask("restore_backup", "ch", backup=name, database=D, into=f"{D}_there")
    same = fine and sql("ch26", ch_sum(f"{D}_there")) == sql("ch26", ch_sum(D))
    refused, why = ask("restore_backup", "ch", backup=name, database=D, into=D)
    check("BACKUP-12", "ClickHouse there and back", good and listed and same and not refused and "already" in why)


def lite(ask, saved, check, home):
    def rows(path):
        base = sqlite3.connect(path)
        try:
            return base.execute("select count(*), sum(id), max(note) from notes").fetchall()
        finally:
            base.close()

    base = sqlite3.connect(f"{home}/lab.db")
    base.executescript("pragma journal_mode = wal; create table notes (id integer primary key, note text); with recursive g (i) as (select 1 union all select i + 1 from g where i < 200000) insert into notes select i, 'note ' || i from g;")
    base.commit()
    want = rows(f"{home}/lab.db")
    good, text = ask("back_up", "lite")
    path = saved(text) if good else ""
    listed = path in ask("list_backups", "lite")[1]
    base.execute("delete from notes where id > 10")
    base.commit()
    fine, _ = ask("restore_backup", "lite", backup=path)
    new = rows(f"{home}/{os.path.basename(path)[:3]} restored.db") if fine else []
    over, told = ask("restore_backup", "lite", backup=path, into=f"{home}/lab.db")
    before = rows(f"{home}/lab.db.before") if over else []
    check("BACKUP-13", "SQLite there and back", good and listed and rows(path) == want and new == want and over and rows(f"{home}/lab.db") == want and before[0][0] == 10 and "lab.db.before" in told)
    base.close()


def refusals(pg, ask, saved, check, person, home):
    asked = len(person.seen)
    archive = glob.glob(f"{home}/**/Of compressed*.dump", recursive=True)[0]
    plain = glob.glob(f"{home}/**/Of sql*.sql", recursive=True)[0]
    before = left(pg, "pg")
    old, why = ask("back_up", "pg19")
    fits = pg == "pg19" or (not old and "older than the server" in why)
    wrong = [ask("restore_backup", "lite", backup=archive), ask("restore_backup", "shut", backup=archive), ask("restore_backup", "pg", backup="/none.dump"), ask("back_up", "pg", what="half"), ask("back_up", "my", database="none"), ask("back_up", "lite", what="structure")]
    words = ("PostgreSQL", "never change", "no file", "one of everything", "no database called none", "cannot save that alone")
    quiet = len(person.seen) == asked
    check("BACKUP-14", "What cannot work is refused before anybody is asked", fits and quiet and all(not good and word in text for (good, text), word in zip(wrong, words)))

    person.says = False
    good, why = ask("restore_backup", "pg", backup=archive, into=f"{D}_no")
    person.says = True
    seen = person.seen[-1]
    check("BACKUP-15", "The person says no", not good and "said no" in why and left(pg, "pg") == before and f"{D}_no" in seen["wants"] and "Nothing that is there now changes" in seen["settings"])

    good = True
    for path in (archive, plain):
        cut = f"{home}/cut{os.path.splitext(path)[1]}"
        with open(path, "rb") as f, open(cut, "wb") as out:
            whole = f.read()
            out.write(whole[: len(whole) // 2])
        fine, why = ask("restore_backup", "pg", backup=cut, into=f"{D}_cut")
        # A new database whose rows end halfway is not kept.
        good = good and (not fine or "failed" in why) and (fine or f"{D}_cut" not in left(pg, "pg"))
        if fine:
            sql(pg, f"drop database {D}_cut")
    check("BACKUP-16", "A file that ends too early says so", good)


if __name__ == "__main__":
    sys.exit(main())

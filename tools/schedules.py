"""Runs schedules the way the system does, through the program itself, in a home of its own."""
import json
import os
import sqlite3
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
failed = 0


def check(name, title, good, about=""):
    global failed
    failed += 0 if good else 1
    print(f"{name} {'pass' if good else 'FAIL'} {title}{'' if good else f': {about}'}")


def main():
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        # A stand-in for the system's notifications, so a test never shows one on a real screen.
        os.mkdir(f"{home}/bin")
        shown = f"{home}/shown"
        with open(f"{home}/bin/notify-send", "w") as f:
            f.write(f'#!/bin/sh\nfor a in "$@"; do printf "%s|" "$a"; done >> {shown}\necho >> {shown}\n')
        with open(f"{home}/bin/systemctl", "w") as f:
            f.write(f'#!/bin/sh\necho "$@" >> {home}/timers\n')
        for name in ("notify-send", "systemctl"):
            os.chmod(f"{home}/bin/{name}", 0o755)
        env = dict(os.environ, BLOODQL_HOME=f"{home}/config", XDG_CONFIG_HOME=f"{home}/xdg", HOME=home, PATH=f"{home}/bin:{os.environ['PATH']}")
        for folder in ("config/queries", "config/boards"):
            os.makedirs(f"{home}/{folder}")
        db = sqlite3.connect(f"{home}/shop.db")
        db.executescript("create table orders(id integer, note text); insert into orders values (9007199254740993, 'a, \"b\"'), (2, null), (3, '')")
        with open(f"{home}/config/connections.toml", "w") as f:
            for name, changes in (("shop", "allow"), ("safe", "never")):
                f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "sqlite"\nlabel = "local"\nchanges = "{changes}"\nfile = "{home}/shop.db"\n')
        with open(f"{home}/config/connections.toml", "a") as f:
            f.write('[[connection]]\nid = "away"\nname = "away"\nengine = "postgres"\nlabel = "local"\nhost = "127.0.0.1"\nport = "1"\ndatabase = "shop"\nuser = "x"\nencryption = "off"\n')
            f.write(f'[[connection]]\nid = "sealed"\nname = "sealed"\nengine = "sqlite"\nlabel = "local"\ncopies = "never"\nfile = "{home}/shop.db"\n')
        queries = {"All": "select id, note from orders order by id", "None": "select id from orders where id < 0", "Add": "insert into orders values (4, 'new')", "Bad": "select nope from orders"}
        for name, sql in queries.items():
            with open(f"{home}/config/queries/{name}.sql", "w") as f:
                f.write(sql)
        with open(f"{home}/config/boards/Shop.board", "w") as f:
            f.write('number "Orders" { sql select count(*) from orders\n}\n')
        hour_ago = time.strftime("%M %H * * *", time.localtime(time.time() - 3600)).replace(" 0", " ").removeprefix("0")
        plans = [("keep", "All", "shop", "always", "keep", "csv", "never"), ("json", "All", "shop", "always", "file", "json", "never"), ("rows", "None", "shop", "rows", "keep", "csv", "never"), ("changed", "All", "shop", "changed", "notify", "csv", "never"), ("reads", "Add", "shop", "always", "keep", "csv", "never"), ("writes", "Add", "shop", "always", "keep", "csv", "allow"), ("closed", "Add", "safe", "always", "keep", "csv", "allow"), ("bad", "Bad", "shop", "always", "keep", "csv", "never")]
        with open(f"{home}/config/schedules.toml", "w") as f:
            for name, query, on, tell, then, form, changes in plans:
                f.write(f'[[schedule]]\nid = "{name}"\nquery = "{query}"\nconnection = "{on}"\ncron = "{hour_ago if name == 'bad' else '0 9 * * *'}"\ntell = "{tell}"\nthen = "{then}"\nform = "{form}"\nchanges = "{changes}"\n')
            for name, on, keep, state in (("back", "shop", "2", "off"), ("lost", "away", "1", "off"), ("sealed", "sealed", "1", "off"), ("forever", "shop", "many", "off")):
                f.write(f'[[schedule]]\nid = "{name}"\nbackup = "everything"\ndatabase = "shop"\nfolder = "{home}/saved/{name}"\nkeep = "{keep}"\nconnection = "{on}"\ncron = "0 3 * * *"\nform = "compressed"\nagain = "0"\n')
            f.write('[[schedule]]\nid = "board"\nboard = "Shop"\nconnection = "shop"\ncron = "0 9 * * *"\nthen = "file"\nform = "pdf"\n')

        def run(name, *more):
            done = subprocess.run([f"{ROOT}/build/bloodql", "run", name, *more], env=env, capture_output=True, text=True, timeout=30)
            return done.returncode, done.stdout.strip()

        def count():
            return db.execute("select count(*) from orders").fetchone()[0]

        def notes():
            return open(shown).read() if os.path.exists(shown) else ""

        code, said = run("keep")
        path = said.removeprefix("told ")
        text = open(path, newline="").read() if os.path.exists(path) else ""
        check("SCHED-07", "A result is saved exactly, with long ids, quotes, null and nothing", code == 0 and text == 'id,note\r\n2,\r\n3,""\r\n9007199254740993,"a, ""b"""\r\n', (said, text))
        code, said = run("json")
        path = said.removeprefix("told ")
        rows = json.load(open(path)) if os.path.exists(path) else []
        check("SCHED-07", "JSON holds the same", code == 0 and path.startswith(f"{home}/config/exports/") and rows == [{"id": 2, "note": None}, {"id": 3, "note": ""}, {"id": 9007199254740993, "note": 'a, "b"'}], (said, rows))
        code, said = run("rows")
        check("SCHED-08", "No rows, nothing told", code == 0 and said == "quiet", said)
        first, second = run("changed"), run("changed")
        check("SCHED-08", "The same result is told once", first == (0, "told 3 rows") and second == (0, "quiet") and notes().count("3 rows") == 1, (first, second, notes()))
        code, said = run("reads")
        check("SCHED-09", "A schedule only reads", code == 1 and count() == 3 and "Add failed" in notes(), (said, count(), notes()))
        code, said = run("closed")
        check("SCHED-09", "A connection that never allows changes has the last word", code == 1 and count() == 3 and "never allows changes" in said, (said, count()))
        code, said = run("writes")
        check("SCHED-09", "With both allowed it changes data, once", code == 0 and count() == 4, (said, count()))
        code, said = run("changed")
        check("SCHED-08", "A changed result is told again", said == "told 4 rows", said)
        code, said = run("board")
        path = said.removeprefix("told ")
        check("SCHED-10", "A board becomes a PDF without a window", code == 0 and os.path.exists(path) and open(path, "rb").read(5) == b"%PDF-", said)
        # The files of the first two runs would have the same name within a minute, so they are numbered.
        os.makedirs(f"{home}/saved/back")
        foreign = f"{home}/saved/back/shop 2020-01-01 0300.db"
        with open(foreign, "w") as f:
            f.write("somebody else put this here")
        made = []
        for _ in range(4):
            before = set(os.listdir(f"{home}/saved/back"))
            code, said = run("back")
            made += sorted(set(os.listdir(f"{home}/saved/back")) - before)
        left = sorted(os.listdir(f"{home}/saved/back"))
        check("SCHED-25", "The last two stay, and so does a file of somebody else", code == 0 and len(made) == 4 and set(left) == {*made[2:], os.path.basename(foreign)} and "removed 1 old one" in said, (said, made, left))
        with sqlite3.connect(f"{home}/saved/back/{made[-1]}") as copy:
            rows = copy.execute("select count(*) from orders").fetchone()[0]
        copy.close()
        check("SCHED-25", "A backup holds every row", rows == count(), rows)
        os.makedirs(f"{home}/saved/lost")
        kept = f"{home}/saved/lost/shop 1.dump"
        with open(kept, "w") as f:
            f.write("a good one from yesterday")
        os.makedirs(f"{home}/config/runs", exist_ok=True)
        with open(f"{home}/config/runs/lost.files", "w") as f:
            f.write(kept)
        code, said = run("lost")
        check("SCHED-25", "A run that fails removes nothing and says why", code == 1 and os.listdir(f"{home}/saved/lost") == ["shop 1.dump"] and "Backup of shop failed" in notes(), (said, os.listdir(f"{home}/saved/lost")))
        code, said = run("sealed")
        check("SCHED-25", "Rows that are never copied are not backed up", code == 1 and "never lets rows" in said and not os.path.exists(f"{home}/saved/sealed"), said)
        run("forever"), run("forever")
        check("SCHED-25", "A number nobody can read keeps every file", len(os.listdir(f"{home}/saved/forever")) == 2, os.listdir(f"{home}/saved/forever"))
        os.makedirs(f"{home}/config/runs", exist_ok=True)

        def last(name, seconds_ago):
            with open(f"{home}/config/runs/{name}.at", "w") as f:
                f.write(str(int(time.time()) - seconds_ago))

        last("bad", 3 * 86400)
        code, said = run("bad", "--timer")
        gone = run("nobody")
        again = run("bad", "--timer")
        check("SCHED-12", "Started again for nothing, it does nothing", again == (0, ""), again)
        kept = open(f"{home}/config/runs/bad.tsv").read().split("\t")
        check("SCHED-11", "A failure is shown and written down", code == 1 and "nope" in said and "Bad failed" in notes() and kept[1] == "late" and kept[4] == "failed" and gone[0] == 1, (said, kept, gone))
        private = [p for p in ("config/runs/keep.tsv", "config/runs/keep.last") if os.stat(f"{home}/{p}").st_mode & 0o077]
        check("SCHED-11", "Results and history are for their owner only", not private or os.stat(f"{home}/config/runs").st_mode & 0o077 == 0, private)
        units = f"{home}/xdg/systemd/user"
        done = subprocess.run([f"{ROOT}/build/bloodql", "schedules"], env=env, capture_output=True, text=True, timeout=30)
        told = open(f"{home}/timers").read() if os.path.exists(f"{home}/timers") else ""
        files = sorted(os.listdir(units)) if os.path.isdir(units) else []
        good = done.returncode == 0 and len(files) == 26 and told.count("enable bloodql-") == 13
        check("SCHED-14", "Every schedule is handed to the system", good, (done.stderr, files, told))
        verified = subprocess.run(["systemd-analyze", "--user", "verify", *[f"{units}/{f}" for f in files]], capture_output=True, text=True, timeout=30)
        about = [l for l in verified.stderr.splitlines() if "bloodql" in l]
        check("SCHED-14", "systemd finds nothing wrong with the files", files and not about, about)
        with open(f"{home}/config/schedules.toml") as f:
            text = f.read()
        with open(f"{home}/config/schedules.toml", "w") as f:
            f.write(text.replace('id = "keep"', 'id = "keep"\nstate = "paused"'))
        subprocess.run([f"{ROOT}/build/bloodql", "schedules"], env=env, capture_output=True, timeout=30)
        check("SCHED-14", "A paused schedule is taken back", len(os.listdir(units)) == 24 and "disable --now bloodql-keep.timer" in open(f"{home}/timers").read(), sorted(os.listdir(units)))
        # Alerts, which look at one number.
        db.executescript("create table money(total numeric)")
        for name, sql in {"Total": "select 'today', total from money", "Words": "select 'many'"}.items():
            with open(f"{home}/config/queries/{name}.sql", "w") as f:
                f.write(sql)
        with open(f"{home}/config/boards/Shop.board", "w") as f:
            f.write('number "Orders" { sql select count(*) from orders\n}\nnumber "Total" { sql select total from money\n}\n')
        with open(f"{home}/config/schedules.toml", "w") as f:
            for name, what, tell, line, more in (("over", 'query = "Total"', "above", "1,000", ""), ("under", 'query = "Total"', "below", "500", ""), ("moves", 'query = "Total"', "moved", "20", ""), ("words", 'query = "Words"', "above", "1", ""),
                                                 ("tile", 'board = "Shop"', "above", "1000", 'form = "pdf"\ntile = "Total"\n'), ("nowhere", 'board = "Shop"', "above", "1", 'form = "pdf"\ntile = "Totals"\n')):
                f.write(f'[[schedule]]\nid = "{name}"\n{what}\nconnection = "shop"\ncron = "0 9 * * *"\nthen = "notify"\ntell = "{tell}"\nline = "{line}"\n{more}')

        def when(total, *names):
            db.execute("delete from money")
            if total is not None:
                db.execute("insert into money values (?)", (total,))
            db.commit()
            return [run(name)[1] for name in names]

        over = [when(n, "over")[0] for n in (900, 1200, 1300, 1000, 1000.5)]
        check("ALERT-01", "A number over the line is told once, until it was back", over == ["quiet 900", "told 1200 is above 1000", "quiet 1300", "quiet 1000", "told 1000.5 is above 1000"], over)
        under = [when(n, "under")[0] for n in (499, 498, 700, 0)]
        check("ALERT-01", "The first run tells when it is over already", under == ["told 499 is below 500", "quiet 498", "quiet 700", "told 0 is below 500"], under)
        moves = [when(n, "moves")[0] for n in (100, 119, 150, 75)]
        check("ALERT-02", "A change by enough percent is told with both numbers", moves == ["quiet 100", "quiet 119", "told 150, up 26.1% from 119", "told 75, down 50% from 150"], moves)
        tile = [when(n, "tile")[0] for n in (10, 5000)]
        check("ALERT-04", "A tile of a board can be watched", tile == ["quiet 10", "told 5000 is above 1000"], tile)
        silent = when(None, "over", "tile") + [run("words")[1], run("nowhere")[1]]
        good = "no rows" in silent[0] and "not a number" in silent[1] and "not a number" in silent[2] and "no tile called Totals. It has Orders, Total" in silent[3]
        check("ALERT-05", "An alert that cannot see its number says so", good and notes().count(" failed|") >= 4, silent)
        check("ALERT-05", "And the number before is still the one to compare with", when(1100, "over") == ["quiet 1100"])
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

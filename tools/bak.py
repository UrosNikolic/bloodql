"""Backs up databases of SQL Server through the program itself, brings them back and compares what came out."""
import os
import re
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import arriving
import files
import lab

D = "backing_test"
ODD = "backing_ž [it's]_test"
SETUP = f"""
create database {D};
GO
alter database {D} add filegroup more;
alter database {D} add file (name = 'more''s', filename = '/var/opt/mssql/data/{D}_more.ndf', size = 8MB) to filegroup more;
alter database {D} add log file (name = 'second log', filename = '/var/opt/mssql/data/{D}_second.ldf', size = 8MB);
GO
use {D};
GO
create table people (id int identity primary key, name nvarchar(200) not null, raw varbinary(20), price decimal(18, 4), at datetime2(7)) on more;
create table [Odd ]]one] (id int primary key, person int references people (id), note nvarchar(100));
insert into people (name, raw, price, at) select top (60000) concat(N'naïve 日本 ', row_number() over (order by (select 1))), convert(varbinary(20), a.object_id), a.column_id / 3.0, '2026-01-02 03:04:05.6789012' from sys.all_columns a cross join sys.all_columns b;
insert into [Odd ]]one] select id, id, N'it''s' from people where id <= 500;
GO
create view grown as select id, name from people where id > 100;
GO
"""
SUM = "set nocount on; select count(*), checksum_agg(binary_checksum(*)) from people; select count(*), checksum_agg(binary_checksum(*)) from [Odd ]]one]; select count(*) from grown;"


def main():
    server = sys.argv[1] if len(sys.argv) > 1 else "ms22"
    sql = lambda text, database="master": lab.sqlserver(server, "-Q", text, database=database).stdout
    names = lambda: {one.strip() for one in sql("set nocount on; select name from sys.databases where name like 'backing%'").splitlines() if one.strip()}
    states = lambda: sql("set nocount on; select name, state_desc from sys.databases where state <> 0 and name like 'backing%'").strip()
    on_disk = lambda what: subprocess.run(["docker", "exec", lab.container(server), "bash", "-c", f"ls /var/opt/mssql/data | grep -F -- '{what}'"], capture_output=True, text=True).stdout.split("\n")[:-1]
    stamp = f"backing {time.time_ns()}"
    # The name a schedule gives has the day and the minute in it.
    planned = []

    def clean():
        for one in names():
            quoted = one.replace("]", "]]")
            sql(f"alter database [{quoted}] set single_user with rollback immediate; drop database [{quoted}]")
        subprocess.run(["docker", "exec", lab.container(server), "bash", "-c", f"rm -f '/var/opt/mssql/data/{stamp}'* /var/opt/mssql/data/backing_test_big*"], check=True)
        for one in planned:
            subprocess.run(["docker", "exec", lab.container(server), "rm", "-f", f"/var/opt/mssql/data/{one}"], check=True)

    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = arriving.settle(home)
        with open(f"{home}/config/connections.toml", "w") as f:
            for name, base, user, word, changes in (("sa", D, "sa", lab.STRONG, "ask"), ("odd", ODD, "sa", lab.STRONG, "never"), ("big", f"{D}_big", "sa", lab.STRONG, "ask"), ("weak", "shop", "reader", "Lab-only-2", "ask")):
                f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "sqlserver"\nlabel = "local"\nchanges = "{changes}"\nagents = "ask"\nhost = "127.0.0.1"\nport = "{lab.SERVERS[server][0]}"\ndatabase = "{base}"\nuser = "{user}"\nencryption = "required"\npassword_from = "printf {word}"\n')
        # A stand-in for the system's notifications, so a test never shows one on a real screen.
        with open(f"{home}/bin/notify-send", "w") as f:
            f.write("#!/bin/sh\n")
        os.chmod(f"{home}/bin/notify-send", 0o755)
        with open(f"{home}/config/schedules.toml", "w") as f:
            for name, on in (("nightly", "sa"), ("refused", "weak")):
                f.write(f'[[schedule]]\nid = "{name}"\nbackup = "everything"\ndatabase = "{D if on == "sa" else "shop"}"\nkeep = "2"\nconnection = "{on}"\ncron = "0 3 * * *"\nform = "compressed"\nagain = "0"\n')
        person = arriving.Person(f"{home}/config")
        agent = files.Agent(env)
        told = []

        def ask(tool, on, **more):
            if tool == "restore_backup":
                more.setdefault("reason", "A test")
            good, text = agent.tool(tool, connection=on, **more)
            told.append(f"{tool} {on} {more}: {good} {text}")
            return good, text

        def check(name, title, good):
            files.check(name, title, good, "\n".join(told[-8:]))
            told.clear()

        where = lambda text: re.search(r", on the server as (.+)$", text).group(1)
        try:
            clean()
            lab.sqlserver(server, database="master", input=SETUP)
            want = sql(SUM, D)
            good, text = ask("back_up", "sa", name=stamp)
            path = where(text) if good else ""
            listed = ask("list_backups", "sa")[1]
            fine, _ = ask("restore_backup", "sa", backup=path, into=f"{D}_there")
            same = fine and sql(SUM, f"{D}_there") == want
            check("BACKUP-22", "SQL Server there and back, with several files", good and same and path in listed.split("\n")[0] and "MB" in text)

            again, why = ask("back_up", "sa", name=stamp)
            refused, no = ask("restore_backup", "sa", backup=path, into=D.upper())
            check("BACKUP-22", "a name that is taken is refused, for the backup and for the database", not again and "already" in why and not refused and "already" in no)

            fine, _ = ask("restore_backup", "sa", backup=path)
            made = names()
            sql(f"alter database {D}_there modify name = backing_renamed")
            other, _ = ask("restore_backup", "sa", backup=path, into=f"{D}_there")
            check("BACKUP-22", "it finds a free name itself, and files that are left from a renamed database are no hindrance", fine and f"{D}_restored" in made and other and sql(SUM, f"{D}_there") == want)

            run = lambda name: subprocess.run([f"{ROOT}/build/bloodql", "run", name], env=env, capture_output=True, text=True, timeout=60)
            done = run("nightly")
            told.append(f"{done.returncode} {done.stdout} {done.stderr}")
            found = re.search(rf"{D} \d{{4}}-\d\d-\d\d \d{{4}}\.bak", done.stdout + ask("list_backups", "sa")[1].split("\n")[0])
            planned.extend([found.group(0)] if found else [])
            fine = found and ask("restore_backup", "sa", backup=found.group(0), into=f"{D}_nightly")[0]
            no = run("refused")
            told.append(f"{no.returncode} {no.stdout} {no.stderr}")
            check("BACKUP-25", "a schedule makes one on the server, which comes back whole, and says why when it may not", done.returncode == 0 and fine and sql(SUM, f"{D}_nightly") == want and no.returncode == 1 and "permission" in (no.stdout + no.stderr).lower())

            listed = ask("list_backups", "sa")[1]
            if planned:
                subprocess.run(["docker", "exec", lab.container(server), "rm", "-f", f"/var/opt/mssql/data/{planned[0]}"], check=True)
            after, weak = ask("list_backups", "sa")[1], ask("list_backups", "weak")[1]
            check("BACKUP-26", "a backup whose file is gone is not offered any more, to anybody", planned and planned[0] in listed and planned[0] not in after and planned[0] not in weak and path in after and path in weak)

            sql(f"create database [{ODD.replace(']', ']]')}]")
            sql("create table t (n int); insert into t values (7)", ODD)
            good, text = ask("back_up", "odd", name=f"{stamp} ž ' [x]")
            odd = where(text) if good else ""
            fine, _ = ask("restore_backup", "sa", backup=odd, into="backing_/:*\"<'>_test")
            back = sql("set nocount on; select n from t", "backing_/:*\"<'>_test").strip() if fine else ""
            check("BACKUP-22", "names with signs that a folder cannot have come back too, also from a connection that never changes anything", good and fine and back == "7")

            # Looking into a file makes the server open it, wherever that is.
            person.seen.clear()
            fine, _ = ask("restore_backup", "sa", backup=path, into=f"{D}_known")
            known = [r["wants"] for r in person.seen]
            person.seen.clear()
            person.says = False
            no, why = ask("restore_backup", "sa", backup="//192.0.2.1/share/x.bak", into=f"{D}_wrong")
            person.says = True
            asked = [r["wants"] for r in person.seen]
            told.append(f"{known} {asked}")
            check("BACKUP-27", "a file that the server did not make itself is not even opened before the person allows it", fine and len(known) == 1 and "restore" in known[0] and not no and "said no" in why and asked == ["read the backup x.bak"])

            # Whoever is second fails, and must leave what the first is writing. Their backup takes a while, and ours comes a little
            # later each time, so it meets the file before, while and after it is written.
            wrong, met = [], 0
            version = sql("select @@version")
            sql(f"create database {D}_slow; alter database {D}_slow set recovery simple")
            sql("select top (300000) cast(replicate('x', 2000) as char(2000)) as x into t from sys.all_columns a cross join sys.all_columns b", f"{D}_slow")
            for i in range(8):
                name = f"{stamp} twice {i}"
                # The app adds the day.
                file = f"{name} {time.strftime('%Y-%m-%d')}.bak"
                theirs = []

                def other():
                    try:
                        sql(f"backup database {D}_slow to disk = N'{file}' with copy_only, checksum")
                        theirs.append(True)
                    except lab.Refused:
                        theirs.append(False)
                turn = threading.Thread(target=other)
                turn.start()
                time.sleep(i * 0.08)
                mine, why = ask("back_up", "sa", name=name)
                turn.join()
                whole = True
                try:
                    sql(f"restore verifyonly from disk = N'{file}' with checksum")
                except lab.Refused as e:
                    whole = str(e)
                met += not mine or not theirs[0]
                # 2025 often ruins the file by itself when two begin at once, with its own tools as well, and may tell the first that all
                # went well. Then ours has to say so.
                ruined = whole is not True and "incorrectly formed" in whole and (not theirs[0] or "2025" in version)
                late = ruined and mine and "2025" in version
                if not (mine or theirs[0] or ruined) or (whole is not True and not ruined) or (ruined and mine and not late) or "left on the server" in why:
                    wrong.append(f"{i} mine {mine} {why} theirs {theirs} whole {whole}")
            told.clear()
            told.append(f"met {met}")
            told.extend(wrong)
            check("BACKUP-28", "two backups with one name at the same moment leave a whole one", not wrong and met > 1)
            good, text = ask("back_up", "sa", name=f"{stamp} twice ?*")
            check("BACKUP-28", "signs that stand for other files too never reach the name, and those stay", good and not re.search(r"[*?]", where(text)) and len(on_disk(f"{stamp} twice")) == 9)

            wrong = []
            for on, backup, wants in (("sa", "nothing here.bak", "Cannot open backup device"), ("sa", "master.mdf", ""), ("weak", path, "permission"), ("sa", "/etc/passwd", "")):
                good, text = ask("restore_backup", on, backup=backup, into=f"{D}_wrong")
                if good or wants not in text or "terminating" in text:
                    wrong.append(text)
            good, text = ask("back_up", "weak", name=f"{stamp} weak")
            check("BACKUP-23", "what cannot work is said in the words of the server, and leaves nothing", not wrong and not good and "permission" in text.lower() and f"{D}_wrong" not in names() and not on_disk(f"{stamp} weak"))
        finally:
            agent.run.stdin.close()
            agent.run.wait(20)
            clean()
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())

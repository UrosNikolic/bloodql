"""Backs up databases of SQL Server through the program itself, brings them back and compares what came out."""
import os
import re
import subprocess
import sys
import tempfile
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

    def clean():
        for one in names():
            quoted = one.replace("]", "]]")
            sql(f"alter database [{quoted}] set single_user with rollback immediate; drop database [{quoted}]")
        subprocess.run(["docker", "exec", lab.container(server), "bash", "-c", f"rm -f '/var/opt/mssql/data/{stamp}'* /var/opt/mssql/data/backing_test_big*"], check=True)

    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = arriving.settle(home)
        with open(f"{home}/config/connections.toml", "w") as f:
            for name, base, user, word, changes in (("sa", D, "sa", lab.STRONG, "ask"), ("odd", ODD, "sa", lab.STRONG, "never"), ("big", f"{D}_big", "sa", lab.STRONG, "ask"), ("weak", "shop", "reader", "Lab-only-2", "ask")):
                f.write(f'[[connection]]\nid = "{name}"\nname = "{name}"\nengine = "sqlserver"\nlabel = "local"\nchanges = "{changes}"\nagents = "ask"\nhost = "127.0.0.1"\nport = "{lab.SERVERS[server][0]}"\ndatabase = "{base}"\nuser = "{user}"\nencryption = "required"\npassword_from = "printf {word}"\n')
        arriving.Person(f"{home}/config")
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

            sql(f"create database [{ODD.replace(']', ']]')}]")
            sql("create table t (n int); insert into t values (7)", ODD)
            good, text = ask("back_up", "odd", name=f"{stamp} ž ' [x]")
            odd = where(text) if good else ""
            fine, _ = ask("restore_backup", "sa", backup=odd, into="backing_/:*\"<'>_test")
            back = sql("set nocount on; select n from t", "backing_/:*\"<'>_test").strip() if fine else ""
            check("BACKUP-22", "names with signs that a folder cannot have come back too, also from a connection that never changes anything", good and fine and back == "7")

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

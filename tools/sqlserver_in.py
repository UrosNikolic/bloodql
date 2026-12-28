"""Imports files into SQL Server through the program itself, the way an agent does, and compares what arrived.

    tools/sqlserver_in.py HOST:PORT DATABASE [USER]    the password comes from BLOODQL_SQLSERVER_TEST_PASSWORD_FROM, a command"""
import concurrent.futures
import json
import os
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import arriving
import files

check = files.check
T = "dbo.bloodql_arriving_test"
# A type, two values of it in a file, and how SQL Server says them back. The odd and the largest ones are among them.
KINDS = [
    ("int", "2147483647", "2147483647", "-2147483648", "-2147483648"), ("tinyint", "255", "255", "0", "0"), ("smallint", "-32768", "-32768", "7", "7"),
    ("bigint", "-9223372036854775808", "-9223372036854775808", "9223372036854775807", "9223372036854775807"),
    ("decimal(38, 10)", "-1234567890123456789012345678.0123456789", "-1234567890123456789012345678.0123456789", "9999999999999999999999999999.9999999999", "9999999999999999999999999999.9999999999"),
    ("decimal(9, 2)", "9999999.99", "9999999.99", "-0.01", "-0.01"), ("numeric(5)", "12345", "12345", "-1.00", "-1"), ("decimal(38, 38)", "0.00000000000000000000000000000000000001", "0.00000000000000000000000000000000000001", "0", "0." + "0" * 38),
    ("money", "-922337203685477.5808", "-922337203685477.5808", "1.5", "1.5000"), ("smallmoney", "214748.3647", "214748.3647", "0", "0.0000"),
    ("float", "1.7976931348623157e308", "1.7976931348623157e+308", "0.1", "1.0000000000000001e-001"), ("real", "0.1", "1.0000000e-001", "-1.5", "-1.5000000e+000"),
    ("bit", "true", "1", "no", "0"), ("date", "0001-01-01", "0001-01-01", "9999-12-31", "9999-12-31"), ("date", "2024-02-29", "2024-02-29", "1900-03-01", "1900-03-01"), ("date", "2000-02-29", "2000-02-29", "2023-12-31", "2023-12-31"),
    ("time(7)", "23:59:59.9999999", "23:59:59.9999999", "00:00:00", "00:00:00.0000000"),
    ("datetime", "1753-01-01", "1753-01-01T00:00:00", "2026-01-01 24:00:00", "2026-01-02T00:00:00"), ("datetime", "2026-12-26 03:04:05.123456", "2026-12-26T03:04:05.123", "9999-12-31 23:59:59", "9999-12-31T23:59:59"),
    ("smalldatetime", "2026-02-28 12:30:00", "2026-02-28T12:30:00", "1900-01-01", "1900-01-01T00:00:00"),
    ("datetime2(7)", "9999-12-31 23:59:59.9999999", "9999-12-31T23:59:59.9999999", "2000-12-31 23:59:60", "2001-01-01T00:00:00"), ("datetime2(7)", "2026-01-02 03:04:05.123456789", "2026-01-02T03:04:05.1234568", "2026-01-02 03:04:05.1234567+02:00", "2026-01-02T01:04:05.1234567"),
    ("datetime2(0)", "2024-02-29 23:59:59", "2024-02-29T23:59:59", "1999-12-31 24:00:00", "2000-01-01T00:00:00"),
    ("datetimeoffset(7)", "2026-03-01 01:02:03.1234567+14:00", "2026-03-01T01:02:03.1234567+14:00", "1970-01-01 00:00:00Z", "1970-01-01T00:00:00+00:00"),
    ("uniqueidentifier", "01234567-89ab-cdef-0123-456789abcdef", "01234567-89AB-CDEF-0123-456789ABCDEF", "{01234567-89AB-CDEF-0123-456789ABCDEF}", "01234567-89AB-CDEF-0123-456789ABCDEF"),
    ("char(5)", "abc", "abc  ", "é", "é    "), ("varchar(20)", "O'Brien", "O'Brien", "tab\tand \"quote\"", "tab\tand \"quote\""), ("varchar(20) collate Cyrillic_General_CI_AS", "Жук", "Жук", "я", "я"), ("nvarchar(20)", "né 🐦", "né 🐦", "line\nline", "line\nline"), ("nchar(3)", "é", "é  ", "日本語", "日本語"),
    ("varchar(8000)", "x" * 8000, "x" * 8000, "yy", "yy"), ("nvarchar(4000)", "ж" * 4000, "ж" * 4000, "y", "y"), ("varchar(max)", "a long one" * 3000, "a long one" * 3000, "z", "z"), ("nvarchar(max)", "Жук 🐦" * 20000, "Жук 🐦" * 20000, "z", "z"),
    ("text", "old", "old", "z", "z"), ("ntext", "ältere", "ältere", "z", "z"), ("xml", "<a b=\"1\">é</a>", "<a b=\"1\">é</a>", "<r/>", "<r/>"),
    ("binary(4)", "0x01020304", "01020304", "0xff", "FF000000"), ("varbinary(20)", "0x00ff", "00FF", "0x01", "01"), ("varbinary(max)", "0xdeadbeef", "DEADBEEF", "0x02", "02"), ("image", "0x0a", "0A", "0x0b", "0B"),
    ("sql_variant", "some", "some", "other", "other"), ("geography", "POINT (1 2)", "POINT (1 2)", "POINT EMPTY", "POINT EMPTY"), ("geometry", "POINT (3 4)", "POINT (3 4)", "LINESTRING (0 0, 1 1)", "LINESTRING (0 0, 1 1)"), ("hierarchyid", "/1/2/", "/1/2/", "/", "/"),
]


def said(i, kind):
    """The column as text, written by SQL Server."""
    name = f"[c {i}]] ']"
    if kind.startswith("geo"):
        return f"{name}.STAsText()"
    if kind == "hierarchyid":
        return f"{name}.ToString()"
    if kind == "image":
        name = f"convert(varbinary(max), {name})"
    styles = {"money": 2, "smallmoney": 2, "image": 2, "float": 3, "real": 1, "date": 23, "time(7)": 121}
    style = 2 if "binary" in kind else 126 if "datetime" in kind else styles.get(kind, 0)
    return f"convert(nvarchar(max), {name}, {style})"


def crowd(agent, env):
    """Reads the lists of everything there is while others make and drop tables, which SQL Server settles by ending somebody's read."""
    over, wrong, lists = time.time() + 6, [], 0

    def busy(i):
        name, other = f"dbo.bloodql_crowd_{i}", files.Agent(env)
        # Whoever makes tables wins, so it is always a read that ends.
        make = (f"set deadlock_priority high; create table {name} (id int identity primary key, a int not null default 1, b nvarchar(40)); create index by_a on {name} (a, b); "
                f"alter table {name} add c as (a * 2); alter table {name} add constraint {name[4:]}_check check (a > 0); "
                f"exec sp_addextendedproperty 'MS_Description', 'x', 'schema', 'dbo', 'table', '{name[4:]}'; create statistics s on {name} (b); drop table {name}")
        while time.time() < over:
            other.tool("propose_change", connection="s", reason="A test", changes=[{"sql": make}])
        other.tool("propose_change", connection="s", reason="A test", changes=[{"sql": f"drop table if exists {name}"}])
        other.run.stdin.close()
        other.run.wait(20)

    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        others = [pool.submit(busy, i) for i in range(6)]
        while time.time() < over:
            for tool, more in (("list_tables", {}), ("describe_table", {"table": T}), ("get_diagram", {}), ("get_sizes", {}), ("search_schema", {"text": "note"})):
                good, answer = agent.tool(tool, connection="s", **more)
                lists += 1
                if not good:
                    wrong.append(answer[:300])
        for one in others:
            one.result()
    check("MSSQL-17", "The lists always come while others make and drop tables", not wrong and lists > 100, (lists, wrong[:3]))


def main():
    host, port = sys.argv[1].rsplit(":", 1)
    with tempfile.TemporaryDirectory(prefix="bloodql-") as home:
        env = dict(os.environ, BLOODQL_HOME=f"{home}/config", HOME=home)
        os.makedirs(f"{home}/config")
        word = json.dumps(os.environ["BLOODQL_SQLSERVER_TEST_PASSWORD_FROM"])
        with open(f"{home}/config/connections.toml", "w") as f:
            f.write(f'[[connection]]\nid = "s"\nname = "s"\nengine = "sqlserver"\nlabel = "local"\nchanges = "ask"\nagents = "ask"\nhost = "{host}"\nport = "{port}"\ndatabase = "{sys.argv[2]}"\nuser = "{(sys.argv[3:] or ["sa"])[0]}"\nencryption = "required"\npassword_from = {word}\n')
        arriving.Person(f"{home}/config")
        agent = files.Agent(env)

        def sql(text, many=None):
            good, answer = agent.tool("propose_change", connection="s", reason="A test", changes=[{"sql": text} | ({} if many is None else {"rows": many})])
            assert good, (answer, text[:300])

        def rows(text):
            good, answer = agent.tool("run_query", connection="s", sql=text)
            return json.loads(answer)["rows"] if good else answer

        def bring(name, data, **more):
            with open(f"{home}/{name}", "w") as f:
                f.write(data if isinstance(data, str) else "".join(json.dumps(r, ensure_ascii=False) + "\n" for r in data))
            return agent.tool("import_file", connection="s", file=f"{home}/{name}", table=T, reason="A test", **more)

        try:
            wrong = {}
            for must in (False, True):
                sql(f"drop table if exists {T}; create table {T} (id int identity primary key" + "".join(f", [c {i}]] '] {k[0]}{' not null' if must else ''}" for i, k in enumerate(KINDS)) + ")")
                name = lambda i: f"c {i}] '"
                lines = [{"id": 5} | {name(i): k[1] for i, k in enumerate(KINDS)}, {"id": -3} | {name(i): k[3] for i, k in enumerate(KINDS)}]
                want = {"5": [k[2] for k in KINDS], "-3": [k[4] for k in KINDS]}
                if not must:
                    lines.insert(1, {"id": 7} | {name(i): None for i in range(len(KINDS))})
                    want["7"] = [None] * len(KINDS)
                good, answer = bring("kinds.jsonl", lines)
                if not good:
                    wrong[f"required {must}"] = answer
                    continue
                got = {}
                for i, k in enumerate(KINDS):
                    # One column at a time, since an answer to an agent has its limits.
                    v = said(i, k[0])
                    v = v if v.startswith("convert") else f"convert(nvarchar(max), {v})"
                    whole = rows(f"select id, datalength({v}) / 2, left({v}, 60), right({v}, 60) from {T} order by id desc")
                    for r in whole if isinstance(whole, list) else [("?", None, whole, "")]:
                        value = want.get(str(r[0]), ["?"] * len(KINDS))[i]
                        # SQL Server counts and cuts in halves of a letter, as UTF-16 has them.
                        wide = None if value is None else value.encode("utf-16-le", "surrogatepass")
                        ends = [None if wide is None else part.decode("utf-16-le", "replace") for part in ((wide or b"")[:120], (wide or b"")[-120:])]
                        if (r[1] if r[1] is None else int(r[1])) != (None if wide is None else len(wide) // 2) or [r[2], r[3]] != ends:
                            wrong[f"{i} {k[0]} {r[0]} required {must}"] = (r[:3], (value or "")[:60])
            check("MSSQL-19", "Every kind of value arrives as it is in the file, and the ids stay what they were", not wrong, wrong)
            # Rows that are there, twice in the file, or without a key.
            def table(more="", rows=""):
                sql(f"drop table if exists {T}")
                sql(f"create table {T} (id int primary key, name nvarchar(40), note nvarchar(40) default 'usual'{more})")
                if rows:
                    sql(f"insert into {T} (id, name, note) values {rows}", 2)

            have = "(1, 'one', 'mine'), (2, 'two', 'mine')"
            data = [{"id": 2, "name": "TWO"}, {"id": 3, "name": "three"}, {"id": 3, "name": "THREE"}, {"id": 4, "name": None}]
            state = lambda: rows(f"select id, name, note from {T} order by id")
            table("", have)
            good, answer = bring("rows.jsonl", data)
            check("MSSQL-20", "A key that is there already stops the import, and the row is named", not good and "3" in answer and state() == [["1", "one", "mine"], ["2", "two", "mine"]], (good, answer, state()))
            good, answer = bring("rows.jsonl", data, rows_already_there="leave")
            check("MSSQL-20", "Left as they are, only new rows come in, and the first of two with one key", good and state() == [["1", "one", "mine"], ["2", "two", "mine"], ["3", "three", "usual"], ["4", None, "usual"]], (answer, state()))
            table("", have)
            good, answer = bring("rows.jsonl", data, rows_already_there="update")
            check("MSSQL-20", "Updated, the last of two counts, and columns the file has not stay", good and state() == [["1", "one", "mine"], ["2", "TWO", "mine"], ["3", "THREE", "usual"], ["4", None, "usual"]], (answer, state()))

            sql(f"drop table if exists {T}")
            sql(f"create table {T} (id int identity primary key, mail nvarchar(40) unique, name nvarchar(40))")
            sql(f"insert into {T} (mail, name) values ('a@x', 'A'), (null, 'N')", 2)
            good, answer = bring("mails.jsonl", [{"mail": "A@X", "name": "again"}, {"mail": "b@x", "name": "B"}], rows_already_there="update", matched_by="mail")
            check("MSSQL-20", "Another key counts the way the database compares, and new rows get their number", good and rows(f"select mail, name from {T} where mail is not null order by mail") == [["a@x", "again"], ["b@x", "B"]], (answer, rows(f"select * from {T}")))
            good, answer = bring("ids.jsonl", [{"id": 900, "mail": "c@x", "name": "C"}])
            sql(f"insert into {T} (mail, name) values ('d@x', 'D')", 1)
            check("MSSQL-20", "After ids from a file the database counts on behind them", good and rows(f"select id from {T} where mail in ('c@x', 'd@x') order by id") == [["900"], ["901"]], (answer, rows(f"select * from {T}")))

            # What the table asks of its rows.
            table(", small int check (small < 10), other int references " + T + "(id)", have)
            for name, line, word in (("a check", {"id": 5, "small": 50}, "CHECK"), ("a link", {"id": 5, "other": 77}, "FOREIGN KEY"), ("a key", {"id": 2}, "2"), ("a length", {"id": 5, "name": "x" * 41}, "40"), ("a number", {"id": "five"}, "number")):
                lines = [{"id": 100 + i, "name": "fine"} for i in range(700)]
                lines.insert(333, line)
                good, answer = bring("broken.jsonl", lines)
                check("MSSQL-21", f"One row among 700 that breaks {name} is named, and nothing comes in", not good and "Line 334" in answer and answer.count("Line ") == 1 and word in answer and len(state()) == 2, (answer[:400], len(state())))
                good, answer = bring("broken.jsonl", lines, skip_bad_rows="yes")
                check("MSSQL-21", f"Told to leave it out, the other 700 come in without the one that breaks {name}", good and "700 rows" in answer and len(rows(f"select id from {T} where id >= 100 and id < 200")) == 100, answer[:400])
                sql(f"delete from {T} where id > 2", 700)
            table()
            sql(f"create or alter trigger dbo.bloodql_arriving_fires on {T} after insert as begin set nocount on; update t set note = 'fired' from {T} t join inserted i on i.id = t.id end")
            good, answer = bring("fires.jsonl", [{"id": 1, "name": "a"}, {"id": 2, "name": "b"}])
            check("MSSQL-21", "Triggers run for rows from a file", good and state() == [["1", "a", "fired"], ["2", "b", "fired"]], (answer, state()))
            left = rows("select name from tempdb.sys.tables where name like '#bloodql%'")
            check("MSSQL-21", "No waiting table stays behind", left == [], left)
            crowd(agent, env)
        finally:
            agent.tool("propose_change", connection="s", reason="A test", changes=[{"sql": f"drop table if exists {T}"}])
            agent.run.stdin.close()
            agent.run.wait(20)
    return 1 if files.failed else 0


if __name__ == "__main__":
    sys.exit(main())

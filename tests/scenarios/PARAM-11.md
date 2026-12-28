# PARAM-11 SQL Server asks for names with an at sign

**Steps.** Write `select … where employee = @who and at > @since` on SQL Server and run it. Then run a script that declares `@x`, and `exec` a procedure with `@employee = 5`

**Expected.** The first shows a field for each name and runs with what is typed. Large and small letters are one name. A type and a usual value are kept as `-- @since date = …`. Scripts and calls run as they are, and nothing is asked

**Why it exists.** It said "Must declare the scalar variable", although that is how everybody writes a parameter on SQL Server.

**Checked by.** `PARAM-11` in `app/tsql_tests.blood`, and by hand

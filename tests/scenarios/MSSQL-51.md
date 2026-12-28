# MSSQL-51 The diagram asks SQL Server little

**Steps.** Open the diagram and a table's structure on SQL Server 2019, 2022 and 2025, and look at what the questions cost the server.

**Expected.** Nothing is worked out for every column of the server. The diagram of the test database is there within 10 ms on every version. A server without the newer columns of `sys.columns` gets the same answer.

**Why it exists.** SQL Server 2019 asked a function about over a thousand columns before it picked the tables, which took 45 ms each time and waited for locks.

**Checked by.** `MSSQL-51` in `app/sqlserver_tests.blood`, and by hand with the measured plan

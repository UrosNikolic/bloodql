# MSSQL-41 The script of a table makes the same table again

**Steps.** On SQL Server make a table with checks and foreign keys that are off or were never verified, an index that is off, a fill factor and a filter. Make one that is compressed, one with a clustered columnstore index and one with another beside its rows, one with partitions with and without a key, one with XML and spatial indexes, one that keeps its old rows for six months in a table with an odd name, and one that is kept in memory. Ask for the script of each, drop the table, run the script and ask for it again.

**Expected.**

- The script runs, and the second one is the same letter for letter.
- What was off is off again, and what was never verified is not said to be.
- The partitions, the compression, the buckets, the bounding box and how long old rows are kept are all in it.
- An index of a kind that BloodQL does not know is named in a remark, and the rest of the table is still there.
- For a graph, ledger, external or file table it says which of them it is.
- Structure tells where old rows go, and whose old rows a table has.

**Why it exists.** One foreign key that was off was enough to get no script at all.

**Checked by.** `app/sqlserver_tests.blood`

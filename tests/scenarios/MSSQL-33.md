# MSSQL-33 Shapes from a file keep their coordinate system

**Steps.** Import a CSV file into a table with an identity key, a `hierarchyid`, a `geometry`, a `geography` and an `xml` column. Some shapes start with `SRID=27700;`, some are empty. Import a second file that changes one row by its key and adds one. Import a third one with half a point in the middle.

**Expected.** Every shape has its coordinate system, and the numbers of the file are kept. The second file changes one row and adds one. The third one is refused with the line, and nothing of it stays.

**Why it exists.** An export of a table must fit back into it. SQL Server itself only takes shapes without their coordinate system as text.

**Checked by.** `app/sqlserver_tests.blood`

The table has an identity column on purpose. The waiting table once inherited it, and the server then refused the whole file.

Two files follow each other through one connection, since the waiting table of the first once stood in the way of the second.

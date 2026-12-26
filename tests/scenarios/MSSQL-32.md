# MSSQL-32 Tree positions, shapes, XML, old text and vectors can be edited

**Steps.** In a table with a `hierarchyid` key add a row with a `geometry`, a `geography`, an `xml`, a `text`, an `ntext` and, on SQL Server 2025, a `vector`. Change each of them, change it a second time from the old value, empty it, and put it back with the text that the review shows. Write half a point. Delete the row.

**Expected.** Each is stored as it was typed, with its coordinate system. The second change from the old value is refused, since the row is not what it was. Half a point is refused with the server's reason. The row is deleted only while every value is still the one that was read.

**Checked by.** `app/sqlserver_tests.blood`

Sixty circles in the middle of large coordinates count as untouched although some of their digits are written differently by the server.

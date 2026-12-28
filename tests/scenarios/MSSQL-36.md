# MSSQL-36 Suggestions about indexes on SQL Server

**Steps.** On 2019, 2022 and 2025. Make two tables with two links between them and indexes that repeat each other, one the other way around, one with a condition, one unique, one with an included column. Look for one person 100 times and for a column without an index 6 times, which has a bracket and a comma in its name. Open the structure of both tables. Ask the assistant which indexes are never used and which tables are the largest.

**Expected.** An index that another one covers is not needed, also when the other one includes more, and never when it has an included column the other one lacks. The link without an index is named. Indexes nobody read are never used, except the unique ones and those that help a link. The column that queries looked for has the button Add index, and the name with a comma stays one column. The other table has no suggestion. A user without rights on the server still sees the first two kinds.

**Checked by.** `app/sqlserver_tests.blood`

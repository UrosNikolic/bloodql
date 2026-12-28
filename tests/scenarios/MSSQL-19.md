# MSSQL-19 A file fills every type of column on SQL Server exactly

**Steps.** Make a table with a number that counts itself and one column of each of 48 kinds, once all optional and once all required. Import a file with the largest, smallest and oddest values, such as 24:00, a leap second, nine digits of a second, 40,000 letters and column names with ] and '. Import a row with nothing in it as well.

**Expected.** Every value reads back exactly as the file has it. The ids are the ones of the file.

**Why it exists.** Ids of the file were refused or replaced by new ones, so links between tables pointed at the wrong rows. Money lost its cents, and an empty image column was refused.

**Checked by.** `tools/sqlserver_in.py`

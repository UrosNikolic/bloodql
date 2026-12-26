# MSSQL-18 Text in every old alphabet reads as SQL Server itself reads it

**Steps.** On SQL Server 2019, 2022 and 2025 make a column with each kind of old collation, such as Cyrillic, Greek, Arabic, Thai, Japanese, Chinese and Korean. Put every byte and every pair of bytes into it and read it, beside what SQL Server makes of it as `nvarchar`.

**Expected.** Every letter is the same in both. Half a letter shows as �.

**Why it exists.** Everything that was not western came out as wrong letters.

**Checked by.** The test with this name in `app/sqlserver_tests.blood`, against the SQL Servers of the lab

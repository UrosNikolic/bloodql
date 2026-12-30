# DUCK-18 An agent sees every list of a file, and nothing outside of it

**Steps.** Let an agent list tables, settings and sizes. Then let it read a file of the computer, attach a database, load an extension, copy out and change a setting.

**Expected.** The lists come. All the rest is refused.

**Why it exists.** SQL in DuckDB can read and write every file of the computer.

**Checked by.** `app/duck_tests.blood`, on files in the lab folder.

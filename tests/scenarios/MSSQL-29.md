# MSSQL-29 A column on SQL Server changes its type, default and note, and keeps the rest

**Steps.** In the Structure page of a table whose names have quotes, spaces and brackets in them, give a masked text column with its own order of letters and a default more room, and make it required. Change the type and the default of a number, the type of a sparse column, and delete a column that has a default. Give a column a note and a default, change the note and take it away. Add a column with a default and a note. Compare the table with one in another schema that has no notes.

**Expected.** Everything is saved in one go. The mask, the order of letters, sparse and the name of the default stay as they were, and so do the rows. The notes are in the script of the table, with the schema they belong to, and the comparison names each one that differs. When the script of a table cannot be read in full, its types are left alone and the reason is said.

**Why it exists.** SQL Server refused another type and the end of a column that had a default. It also drops the mask of a column whose type changes, without a word, so everybody could have read what was hidden.

**Checked by.** `app/sqlserver_tests.blood`

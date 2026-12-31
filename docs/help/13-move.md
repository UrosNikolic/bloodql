# Bring data in and out

## Import

Search for Import a file and choose it from the list or with the folder in the field. CSV, JSON, Excel, Parquet and SQL work. You see the columns and types before anything is written, and rows that do not fit are listed instead of stopping it. Rows that are there already can be left alone or updated.

## Export

Export below the rows writes what you see, with its filter, to CSV, TSV, JSON, Excel, Parquet, Markdown or SQL.

## Copy to another database

Copy to a database in the menu of a table takes it to any other connection, also from one kind of database to another. The types are translated, and you see the new table first. Rows that the other database cannot keep are listed with their key, and you decide whether the rest goes in without them.

## Backups

Search for Back up. BloodQL uses the tools of the database itself. A backup can be restored into a new database, so nothing you have is overwritten. SQL Server writes its backups on the server itself, into its own folder unless you give a whole path, and also to an address of Azure or S3 that it has the keys for. They stand apart from the backups somebody else schedules, so they never break a row of them.

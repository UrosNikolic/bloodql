# TRINO-26 A new table of a lake lies the way the form says

**Steps.** On Trino, open New table in a schema of Iceberg. Choose ORC under Files, type `day(created_at), city` under Partitions and a column under Sorted by, and create it. Name a column that is not there. Do the same on Hive with every format, and on Delta Lake.

**Expected.** The SQL below shows the options while you type, and the table has them. A column that is not there is named before anything runs. Hive gets the columns of its partitions last by itself. Delta Lake shows partitions only, and a catalog that is no lake shows none of this.

**Checked by.** `app/making.blood`, `app/trino_tests.blood`

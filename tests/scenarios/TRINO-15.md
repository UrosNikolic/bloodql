# TRINO-15 Every kind of catalog gets the types it has, and a table comes back as it was

**Steps.** Behind Trino, make a table with every type the app offers on Iceberg, Hive, Delta Lake, memory and PostgreSQL. Copy a table from PostgreSQL with a value of each kind and an empty row into each of them, and back into a new table.

**Expected.** Every table is made. Every value that comes back is the same, to the last digit and with its time zone. A kind the catalog does not have went as text.

**Why it exists.** Hive has no `not null` and only milliseconds, Delta Lake has no `time`, Iceberg has no `json`, and Trino says so only when the table is made.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.

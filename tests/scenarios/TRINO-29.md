# TRINO-29 The assistant hears how large the tables of a lake are

**Steps.** On an Iceberg catalog behind Trino, ask the assistant which tables are the largest. Ask the same on a catalog that keeps no sizes.

**Expected.** It names the largest tables with their size and rows, without reading a row. A table hidden from the assistant is not in it. On the other catalog it says that the database does not count this.

**Checked by.** `app/trino_tests.blood`

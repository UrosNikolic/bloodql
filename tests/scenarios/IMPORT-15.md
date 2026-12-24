# IMPORT-15 Rows that are there are left alone or updated with one click

**Steps.** Open a table of a thousand products and choose Import. Take a file of which 340 rows are in the table and 200 are not. Choose "Leave alone", read the sentence beside the table name, and import. Fill the table again and do the same with "Update". Then copy a table to another database where half of its rows are.

**Expected.** The sheet counts before anything happens, such as "Updates 340 rows and adds 200". The table holds exactly that afterwards, and the card says the same numbers. The choice is not there for a new table or for ClickHouse.

**Checked by.** `tools/measure.py`, `known_rows`

# SPACE-08 The tables of a lake are asked in a few questions

**Steps.** Open Space on an Iceberg catalog with 60 tables. Do it again with one whose files are gone.

**Expected.** 25 tables are asked at once and show as they come. When a question fails, its tables are asked one by one, and only the broken one is missing.

**Checked by.** `app/space_trino.blood`.

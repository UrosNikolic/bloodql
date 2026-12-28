# FILTER-20 A typed day finds the rows of a number that shows as a time

**Steps.** Open a table of Convex with a `createdAt` that is a number and shows as a date. Type `createdAt > '2026-12-28'` into the filter, then with a time, with `between` and with `in`. Do the same on SQLite and PostgreSQL with a column of seconds that shows as Date and time. Export only the filtered rows. In a query on Convex, run `select * from` the table `where createdAt > '2026-12-28'`.

**Expected.** The filter finds the rows from that day on, and the field keeps the words that were typed. The export has the same rows. The query says below its answer that `createdAt` holds numbers and to write `moment(createdAt) > '2026-12-28'`.

**Why it exists.** The number was compared with a text, which quietly found nothing at all.

**Checked by.** `app/where.blood`, `tools/convex.py` and by hand

# FILTER-15 The filter suggests on every engine

**Steps.** On Postgres, MySQL, SQLite, ClickHouse and Cloudflare D1, filter by a text column with the keys only, then by a column with a space in its name, then by an enum. Do it again with the keys of Vim, in a small window, on a connection that hides personal data, and with suggestions switched off.

**Expected.** Every engine gets the quotes it wants, the most frequent value comes first, and an enum offers its own values. Hidden values are never offered. Switched off, nothing shows until Ctrl Space asks for it.

**Why it exists.** Quotes, types and rows differ on each engine, and only Postgres had been tried.

**Checked by.** `tools/measure.py`

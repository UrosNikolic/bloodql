# CROSS-11 JSON that is only a text

**Steps.** In Postgres, make a table with a `jsonb` column that holds `"just text"`, `"12"`, `""`, `"null"`, `12`, `true`, a list and an object. Copy it into every kind of database and back into Postgres.

**Expected.** Every value is the same JSON as before. In a database that keeps JSON as text, a text still has its quotes.

**Why it exists.** `"just text"` arrived in SQLite and ClickHouse without its quotes, which is no JSON.

A JSON `null` stays one, and a row without a value stays without one. The two used to become the same on the way.

**Checked by.** `tools/crossing.py`

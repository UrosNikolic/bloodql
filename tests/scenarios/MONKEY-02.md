# MONKEY-02 Somebody in a hurry on a real server

**Steps.** The same as MONKEY-01 on PostgreSQL, MySQL and ClickHouse, each seed in a new database that only its own user may touch. `python3 tools/monkey.py --on pg19,my84,ch26 SECONDS SEED` does the same things again.

**Expected.** The app never ends by itself, whatever is done in whatever order, and nothing outside that database is touched.

**Why it exists.** Going to the queries by keyboard with a cell open, and pressing Tab there, once ended the app. On files it never showed.

**Checked by.** `tools/monkey.py`

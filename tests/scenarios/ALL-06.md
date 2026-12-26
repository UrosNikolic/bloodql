# ALL-06 Back after a sleep

**Steps.** Leave an edit waiting for a minute, on Postgres through SSH, on MySQL, and on an SQLite file on another computer. Let the network forget the connection without a word. Then save.

**Expected.** The app asks the quiet connection something small first, makes it again when nothing comes back, and the save goes in within five seconds.

**Checked by.** `rested_postgres`, `rested_mysql` and `rested_sqlite` in `tools/measure.py`

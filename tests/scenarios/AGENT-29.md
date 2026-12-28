# AGENT-29 Reading cannot call what acts, runs SQL or changes a file of SQLite

**Steps.** As an agent that may only read, call functions that run SQL given as text, send messages, take locks, move replication, reset statistics or reach files. On SQLite send pragmas that set something, also behind `explain`, a comment and quotes.

**Expected.** Every one is refused. The file of SQLite is the same byte for byte. Pragmas that only show something still answer.

**Why it exists.** Some of these pass as a plain `select`, so the server alone does not stop them.

**Checked by.** `tools/holes.py`

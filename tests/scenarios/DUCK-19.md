# DUCK-19 One command brings the engine

**Steps.** Run `bloodql get duckdb` twice.

**Expected.** The first time it arrives, also when the server sends it on to another place. The second time nothing is fetched. The request says nothing about anybody.

**Checked by.** `tools/engine.py`.

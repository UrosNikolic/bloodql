# SAVE-06 A file that cannot be read is never written over

**Steps.** Put files with letters that are not UTF-8 in the place of a query, a board, the connections, the schedules, `vimrc` and `waiting.json`. Open, move and save over them, by hand and as an agent.

**Expected.** Every one of them stays as it is, byte for byte. Opening one says that it cannot be read as text, and an agent is told to choose another name.

**Why it exists.** They counted as missing, so saving replaced them and reported success.

**Checked by.** `app/owing_tests.blood`, `tools/measure.py`

# APP-08 Every older version and the new one read the same folder

**Steps.** For each version that people have, open it, choose settings, save two connections, a query, a board and a schedule. Open that folder with the new version, save another query, go back to the older version, and open the new one again.

**Expected.** Every window opens. Every setting, connection, query, board and schedule is the same after each step, in both directions, and the older version shows what was made in between.

**Why it exists.** Until 0.9.5 the setting for motion was yes or no. Later versions wrote a word, so whoever turned motion off and went back had it on again.

**Checked by.** `tools/older.py` and `app/settings.blood`

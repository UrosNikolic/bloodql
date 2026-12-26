# ALL-13 500 statements with a mistake in the middle

**Steps.** Run 500 inserts of which number 250 names a table that is not there, once with Stop and once with Go on in the settings.

**Expected.** With Stop nothing is kept, the message says so, and the caret is at statement 250. With Go on the other 499 are there. On MySQL, where a new table keeps everything before it, the message says that instead.

**Checked by.** `long_script` in `tools/measure.py`

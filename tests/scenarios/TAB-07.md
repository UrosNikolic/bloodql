# TAB-07 Suggestions stay with their query

**Steps.** Write a query of several lines and keep the suggestions open. Go to a tab with a very short query, with Ctrl and Tab. Do the same by pulling the tab out into a window of its own.

**Expected.** The suggestions close and the short query shows.

**Why it exists.** The list looked for its word behind the end of the short query, and the app ended.

**Checked by.** `tools/measure.py`, `app/windows_tests.blood`

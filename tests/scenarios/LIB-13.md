# LIB-13 A history of long queries never keeps the window from opening

**Steps.** Leave the window on the Queries page and close the app. Fill the history with one statement of 40,000 letters, then with 200 of 400 letters, then with 200 of 30,000. Start the app each time. Press the newest run in the history.

**Expected.** The window opens on the Queries page every time. A row shows the beginning of its statement, and a screen reader reads that beginning. A press opens the whole statement.

**Why it exists.** With more than 32 KB of text in the buttons of a page, the app ended while it told screen readers their names, and then again at every start. Reported as #196.

**Checked by.** `tools/measure.py`

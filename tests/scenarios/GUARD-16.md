# GUARD-16 Enter in a dialog asks what its button asks

**Steps.**

1. Set a connection to ask for its name before changes.
2. Choose Import, pick a CSV file and press Enter instead of the Import button.
3. Close the question without typing the name.
4. Do the same with a backup file in Restore.
5. Set the connection to ask for its name before rows leave, open Back up and press Enter.

**Expected.** Each time the name is asked for, and nothing is imported, restored or saved before it is typed. Closing the question leaves the dialog as it was.

**Why it exists.** Up to 0.9.19 Enter in these dialogs did the work without asking, and only the button asked.

**Checked by.** `tools/measure.py`

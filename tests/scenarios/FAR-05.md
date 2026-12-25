# FAR-05 Backups of a file on another computer

**Steps.** Back it up, delete its rows, bring the backup back into it, then into a new file. Try a file that is no database.

**Expected.** The backup lands here. What was there is kept beside it with .before at the end. A file that exists is never written over by a new one, and a bad backup changes nothing.

**Checked by.** `tools/private.py far`

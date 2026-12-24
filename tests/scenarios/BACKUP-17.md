# BACKUP-17 Back beside itself, in the window

**Steps.** Choose Back up in the menu of the open database and press Enter. Choose Restore a backup, press Enter on the file, type a name over the one that is selected, and press Enter. Press Open it on the card.

**Expected.** The restored database has the same rows and indexes. It is saved as a connection of its own and opens without asking for a password.

**Checked by.** `tools/measure.py`

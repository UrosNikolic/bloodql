# ALL-17 The app is killed in the middle of a save

**Steps.** Kill the app while 5,000 edits are on their way, and start it again. Do the same right after the server kept them.

Kill a schedule while its query runs, and an import of four million rows while they are on their way.

**Expected.** The database has all of them or none. After the start the window finds out which by itself. Edits that did not arrive still wait and can be saved, and those that did are gone from the list. The schedule says that it was ended before it was done, and not while it still works. The import leaves no table behind.

**Checked by.** `save_many`, `coming_back` and `killed_at_work` in `tools/measure.py`

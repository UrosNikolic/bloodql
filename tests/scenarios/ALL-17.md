# ALL-17 The app is killed in the middle of a save

**Steps.** Kill the app while 5,000 edits are on their way, and start it again. Do the same right after the server kept them.

**Expected.** The database has all of them or none. After the start the window finds out which by itself. Edits that did not arrive still wait and can be saved, and those that did are gone from the list.

**Checked by.** `save_many` and `coming_back` in `tools/measure.py`

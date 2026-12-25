# COMPLETE-06 Quoted names with any letters

**Steps.** Type `select 'ünïcode' as "naïve"` slowly in the query editor and look at what shows after every letter.

**Expected.** The app goes on, and the name is read with all its letters before the second quote is there.

**Why it exists.** The last byte of a name was taken for its quote. A letter outside English has two or more, so it was cut in half and the app ended.

**Checked by.** `app/complete.blood`, `tools/monkey.py`

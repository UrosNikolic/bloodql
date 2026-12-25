# SAVE-05 Changes that wait for review are never lost without a word

**Steps.** Change a cell while the settings folder cannot be written, then quit. Then break `waiting.json` and start again.

**Expected.** It says that the changes could not be saved, tries again, and Quit asks first. A `waiting.json` that cannot be read gets another name in the same folder, and new changes have a place.

**Why it exists.** They were taken for saved although nothing was written, and a broken file was replaced by an empty one.

**Checked by.** `app/owing_tests.blood`

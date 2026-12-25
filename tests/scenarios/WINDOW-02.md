# WINDOW-02 One review for all windows

**Steps.** Open the same table in two windows. Change a value in one, look at the other, save there. Do the same with a change to a table. Save something slow and try to change something in the other window meanwhile.

**Expected.** Both show the change and offer the review. Once it is saved both read their rows again. While one saves, the other says so and waits.

**Checked by.** `app/windows_tests.blood`, `tools/measure.py`

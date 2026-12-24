# FILTER-11 typed SQL is respected

**Steps.** Type a filter that cannot be chosen while the conditions are open. Press Start over.

**Expected.** The filter works, and a line says that it was typed by hand. Start over shows all rows and an empty condition.

**Checked by.** `tools/measure.py`, choosing_filters

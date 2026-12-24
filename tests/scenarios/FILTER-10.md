# FILTER-10 a filter is saved, copied and used again

**Steps.** Copy the filter as SQL, save it, change it, and choose the saved one.

**Expected.** The copied SQL is the one in the filter. The saved one comes back as it was.

**Checked by.** `tools/measure.py`, choosing_filters

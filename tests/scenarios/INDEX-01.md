# INDEX-01 An index that was stopped halfway

**Steps.** On Postgres, build an index while others work, and hold it up with an open transaction. Stop it. Once save again, and once delete it.

**Expected.** The review looks for the unfinished index and says that it is of no use. Saving again removes it and builds it anew. "Delete it" removes it. An index of that name that works is never touched.

**Checked by.** `index_left` in `tools/measure.py`

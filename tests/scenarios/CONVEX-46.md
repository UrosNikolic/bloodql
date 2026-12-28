# CONVEX-46 A change to another number of documents than expected is not sent

**Steps.**

1. On Convex, run one update that says it changes one document and matches many.
2. The same with a delete, an insert of two, and an update that matches none.
3. Do it all or nothing, and without.
4. Let an agent propose one update with a wrong number of rows, and allow it.

**Expected.** Each time it says how many it would have changed, and every document is as it was.

**Why it exists.** One statement by itself was sent before its documents were counted, so BloodQL said that nothing was changed when it was.

**Checked by.** `tools/convex.py`

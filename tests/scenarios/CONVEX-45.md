# CONVEX-45 Saving in steps is said before the first one

**Steps.**

1. On Convex, change different values in three rows and open the review.
2. Set the same value in three rows, or delete three rows, and open it again.
3. Run two changes at once from the editor, then one update of one row, and one of many rows.
4. Let an agent propose two changes.
5. Do the same on PostgreSQL.

**Expected.** Convex takes the second kind in one step, so nothing is said there, and neither for one row. The review, the question of the editor and the question of the agent say otherwise that a mistake leaves what was saved before it. PostgreSQL still says that nothing changes if one fails.

**Checked by.** `tools/convex_window.py` and `app/marks.blood`

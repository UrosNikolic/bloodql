# MOVE-08 A table with a row that does not fit is skipped, and the others go

**Steps.**

1. Copy several tables to a database that cannot keep one of the values, such as a `NaN` on its way into SQLite, with **Skip the table** chosen.
2. Press **Copy it without those rows** on the card.
3. Let an agent do the first step with `copy_tables`.

**Expected.**

- Every other table goes in with its indexes. A link to or from the table that stayed out is left out as well.
- The card says which table stayed out, the first row that does not fit, its column, its value and the reason.
- The button brings the table in without those rows, with its indexes and links, and the card then says how many rows did not fit.
- The agent reads the same, with up to ten rows for each table.

**Why it exists.** Up to 0.9.19 the first such table ended the whole copy, although the window said that only the table would be skipped.

**Checked by.** `tools/convex.py cross` and the unit test MOVE-07 in `app/trip.blood`

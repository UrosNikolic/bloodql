# FILTER-19 The example in the empty filter fits the table

**Steps.** Open a table with a whole-number id, one with a UUID as its id and an amount, one with texts only, and one with a name in capitals. Hide personal data and open the one with texts again.

**Expected.** The filter field shows `id > 100`, then the amount, then the first text with `like 'a%'`, and a name that needs quotes has them. What it shows could be typed as it is. A hidden column is never the example.

**Why it exists.** Every table showed `id > 100`, also the ones without an id.

**Checked by.** `app/convex_tests.blood` and by hand

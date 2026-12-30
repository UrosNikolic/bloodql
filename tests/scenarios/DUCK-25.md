# DUCK-25 Hidden columns cannot be reached with what only DuckDB can say

**Steps.** With personal data hidden, ask for it through whole rows, columns by number, FROM without SELECT, methods, macros, unpivot, summarize and copies.

**Expected.** Nothing hidden is shown, and queries that give nothing away still run.

**Checked by.** `app/hiding_tests.blood`, on files in the lab folder.

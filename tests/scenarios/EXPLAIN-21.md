# EXPLAIN-21 Advice is right for names with spaces, dots and quotes in them

**Steps.** Measure a statement that looks for one value in a large table without an index, where the schema, the table and the column are called like `"Legacy CRM"."Order No. 5"` and `"Full  Name"`. Do it in the quotes of each engine.

**Expected.** An index is offered, the statement that makes it runs as it is, and the next run uses it.

**Why it exists.** For such names the app said that no index leads to the rows and offered none.

**Checked by.** `app/findings_tests.blood`

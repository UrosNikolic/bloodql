# EXPLAIN-15 A step that a limit ended early is not called misjudged

**Steps.** Read the plan of a statement with a limit, where a loop and a sort give fewer rows than expected.

**Expected.** Neither is marked, since the limit stopped them. What stands below the sort had to run to its end and is still marked.

**Checked by.** `app/steps.blood`

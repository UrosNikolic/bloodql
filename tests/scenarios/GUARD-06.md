# GUARD-06 Statements that would tell

**Steps.** Ask for a hidden column inside a function, a filter, an order, a group, a union, a new name, a whole row, JSON, statistics and definitions.

**Expected.** Each is refused before it reaches the database. Statements that say nothing about what is hidden run.

**Why it exists.** Hiding only the column on screen would leave a filter with which anybody can guess it letter by letter.

**Checked by.** `app/hiding_tests.blood`

# EXPLAIN-20 A table with spaces in its name keeps all of it in a plan

**Steps.** Explain a statement over tables called `Customer Master (DO NOT USE)` and `Order Line`, with and without a short name, on every engine.

**Expected.** The sentences about a step and the advice name the whole table and the whole index, and an index that is offered is made on that table.

**Why it exists.** The plan spoke of a table called Customer, because the name was cut at its first space.

**Checked by.** `app/steps_tests.blood`

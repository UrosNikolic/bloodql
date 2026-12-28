# EXPLAIN-19 What SQL Server says about a plan is not lost

**Steps.** Read a kept plan of SQL Server with several workers, a sort that did not fit in memory, a value of another type, a missing index with names in brackets, and waiting times. Then cut the text off at sixty places.

**Expected.** The rows of all workers are added and the longest of their times counts. Names stand as a person writes them. The index is offered with its extra columns, and the spill and the type are explained. Half a plan never crashes.

**Checked by.** `app/explain_tests.blood`

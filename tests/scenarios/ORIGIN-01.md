# ORIGIN-01 A table that is read twice is noticed

**Steps.** Ask about queries that join a table to itself, and that write names before columns.

**Expected.** A table that is read twice cannot be edited, since a row would have two places.

**Checked by.** `app/origin.blood`

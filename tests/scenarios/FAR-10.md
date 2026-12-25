# FAR-10 A script ends the same way there as here

**Steps.** Run an SQL file with a PRAGMA, a transaction, a trigger and a query on a file here and on one on another computer. Do the same with a file in which some statements fail, once stopping at the first and once leaving them out.

**Expected.** Both files hold the same afterwards, and both reports name the same lines and the same problems. A PRAGMA that only works outside of a transaction still works.

**Checked by.** `tools/private.py far`

# ODBC-04 Cancel and reuse an ODBC session

**Steps.** Run bin/test-odbc. Try writes, a batch and invalid SQL. Stop a long SELECT and run another.

**Expected.** Refuse unsupported statements, report SQLSTATE, stop the long query and return 42 on the same session.

**Checked by.** `app/odbc_tests.blood`

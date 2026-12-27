# ODBC-03 Save a Teradata link

**Steps.** Parse a link with an escaped space, save and reopen it, then try invalid DSNs.

**Expected.** Keep the DSN and user separate from the password. Reject invalid names and ports.

**Checked by.** `app/odbc_tests.blood`

# ODBC-02 Fetch rows through ODBC

**Steps.** Run bin/test-odbc with the SQLite driver. Read two rows with a limit of one.

**Expected.** Keep the name, Unicode, NULL, empty text and all 9,000 bytes. Mark the result as truncated.

**Checked by.** `app/odbc_tests.blood`

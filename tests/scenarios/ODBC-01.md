# ODBC-01 A missing ODBC data source

**Steps.** Open a missing DSN with a synthetic password and run SELECT 1.

**Expected.** Show an error without the password, including when no manager is installed.

**Checked by.** `app/odbc_tests.blood`

# CONN-33 A pasted connection string keeps how much it checks

**Steps.** Paste strings of Npgsql and MySqlConnector with `SSL Mode=VerifyFull`, `VerifyCA` with and without a certificate file, `Prefer`, `Require`, `None` and a word that does not exist.

**Expected.** The connection checks the certificate as the string says. A word that nobody knows asks for the full check.

**Why it exists.** The mode was left out, so a string that asked for a full check came in with encryption alone.

**Checked by.** `MSSQL-46` in `app/sqlserver_tests.blood`

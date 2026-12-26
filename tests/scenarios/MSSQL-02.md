# MSSQL-02 Transaction commands and server actions

**Steps.** Try a transaction, a savepoint, a named rollback and a session stop. Follow a transaction command with an update in the same batch. Open a dashboard on a read-only connection that uses a single session. Ask for a plan or a local backup.

**Expected.** Tell a savepoint from a full rollback. Only offer to end the whole session. Ask before the update. Keep the dashboard on the same session and hide the edit controls. Explain unavailable actions.

**Checked by.** `app/sqlserver_tests.blood` and `app/tsql_tests.blood`

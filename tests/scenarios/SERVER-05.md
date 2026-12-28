# SERVER-05 Somebody left a change to a table open, and the window goes on

**Steps.** On PostgreSQL and SQL Server another session begins a transaction and adds a column to a table, and on MySQL it locks the table. Open that table, then another one, then the first again. Go to Running now under Server. Let the other session roll back, and go back to the rows.

**Expected.**

- After a second it says for whom the rows wait, and Stop lets go.
- Any other table opens at once.
- Running now comes at once as well, with the session that holds the table above the one of the window.
- Once the change is over the rows come by themselves, and a column that was taken back is not in the list any more.
- Structure shows grey shapes until its answer is there.
- A server that takes only one connection, or a connection that is set to one session, does all of it with that one.

**Why it exists.** Everything about the server was asked on the connection that waited, so the page that explains the wait stayed empty exactly when it was needed.

**Checked by.** `tools/measure.py`

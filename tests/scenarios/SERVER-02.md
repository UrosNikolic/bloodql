# SERVER-02 What runs now, who waits for whom, and how it is stopped

**Steps.** On PostgreSQL and MySQL one session changes a row and leaves its transaction open. A second wants to change the same row. Look at what runs, stop the second statement, then end the first session. On ClickHouse run a statement that takes long, and stop it.

**Expected.** The first session stands above the second, which says whom it waits for. Stopping ends the statement and leaves the session. Ending the first session takes its change back, and the page names the table it holds. A session that ended keeps its place, greyed, for a moment, so a click never lands on the one below it.

**Checked by.** `app/server_tests.blood`

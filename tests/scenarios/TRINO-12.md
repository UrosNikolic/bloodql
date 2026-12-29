# TRINO-12 The Server page of Trino counts, shows what runs, stops it and lists the settings

**Steps.** On Trino, run a query three times and open the Server page. Look at the costliest statements, explain one, and start a long query from another window. Stop it from Running now. Open Settings and take the statement of one of them.

**Expected.** The query was counted three times, with its rows and its time. The long query shows with its user, and Stop ends it. The one who ran it reads that somebody stopped it in BloodQL. Every setting has its meaning, and each statement runs as it is.

**Checked by.** `app/server_tests.blood`, against the server `tr484` of the lab.

# CALL-03 A terminal gets rows only where that was allowed

**Steps.** Run a saved query before and after allowing it for the connection, with a query that changes something, with hidden personal data, and where rows may never leave.

**Expected.** Only the allowed one gives rows, as CSV, JSON or a table. Nothing is changed and no file is written over. Each run is in the history and in the log of rows that left.

**Checked by.** `app/calling.blood`

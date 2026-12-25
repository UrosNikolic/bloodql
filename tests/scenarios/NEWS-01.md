# NEWS-01 Notifications of PostgreSQL arrive as they are sent

**Steps.** On PostgreSQL 14 and 19 listen to two channels, one with capitals and a space in its name. Send to them from another session, with text of several lines, with no text, and 300 at once. Change the channels, then stop.

**Expected.** Each one arrives within a second with its channel, its text and the session that sent it, in order and none missing. Changing the channels never stops the wrong statement, and the session can run a query afterwards.

**Checked by.** `app/ops_tests.blood`

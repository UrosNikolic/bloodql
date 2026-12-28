# RUN-05 Running again while a query still runs

**Steps.** Start a slow query, such as `select pg_sleep(5)`. Press Ctrl Enter again, and again. Press Stop in the message, change the query and run it. Start the slow one once more, press Ctrl Enter and wait until it is done.

**Expected.** The second press says that the last run is still going and offers Stop. Stop ends it and the caret is back in the editor. The message goes away by itself when the run is over. Nothing runs twice.

**Why it exists.** The second press did nothing and said nothing, so a changed query looked as if it had run.

**Checked by.** `tools/measure.py`

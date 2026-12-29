# TRINO-06 A filter finds its rows in every kind of column

**Steps.** On Trino, filter a column of each type with every choice the filter offers for it. Close the filter and open it again.

**Expected.** Each filter runs and finds the row it should. Text is found in any case. A day of a column with a time is the whole day. Opened again, the filter shows the same choices.

**Why it exists.** Trino compares no text with a day or an address, has no `ilike` and no weeks, so its filters are written another way.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.

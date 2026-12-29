# TRINO-08 A named value reaches Trino as what it is

**Steps.** On Trino, run queries with named values. Use numbers, texts with a quote, days, moments, yes and no, a list, nothing at all, and a number of rows behind `limit` and `offset`.

**Expected.** Each query finds the rows it should. A text that looks like SQL stays a text. A question mark in a comment is left alone.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.

# IMPORT-19 Odd names and odd values come back exactly

**Steps.** In Postgres, make a table called `Order Items (OLD).v2` with columns such as `select`, `E-Mail` and one with quotes in its name. Fill it with empty texts, single spaces, line breaks of both kinds, the word `NULL`, `=1+1`, `007`, emoji, text from right to left, JSON that is only a text, records, lists, `NaN`, `infinity`, days before the year one and after 9999. Export it in every form and bring each file into an empty table of the same kind.

**Expected.** Every row is the same as before, in every form.

**Checked by.** `tools/arriving.py`

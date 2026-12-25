# PAGE-07 Scrolling up from the end or the middle

**Steps.** Go to the last row of a table, or type a row in the middle, and scroll up until nothing comes any more.

**Expected.** The rows before come by themselves, the same way they do downwards. What is on screen does not jump, and what was selected stays selected. At the top is the first row of the table.

**Checked by.** `app/pages_tests.blood` and `going_through_pages` in `tools/measure.py`

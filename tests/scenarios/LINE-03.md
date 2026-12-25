# LINE-03 A server that stops while it is asked

**Steps.** Stop the server while a query runs. Start it again and run another query.

**Expected.** The app says at once and in plain words that the server went away. The next query just works, without connecting by hand.

**Checked by.** `a_bad_line` in `tools/measure.py`

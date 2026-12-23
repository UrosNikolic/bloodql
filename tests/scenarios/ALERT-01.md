# ALERT-01 A number tells once when it crosses a line

**Steps.** Watch a number with a line of 1,000. Let it go under, over, further over, back and over again.

**Expected.** It is told each time it crosses, and not while it stays there. The first run tells when it is over the line already.

**Why it exists.** An alert that repeats itself every hour is soon ignored.

**Checked by.** `app/schedules.blood`, `tools/schedules.py`

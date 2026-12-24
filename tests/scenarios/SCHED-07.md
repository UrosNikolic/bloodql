# SCHED-07 A result is saved exactly

**Steps.** Run a schedule with a long id, quotes, null and an empty text, as CSV and as JSON.

**Expected.** Every value is as the database wrote it. In JSON a number is a number with all its digits, and not a text.

**Why it exists.** Long ids must not lose digits on the way into the file. JSON held them as text before, which made every sum in another program fail. Some programs, such as those in JavaScript, still round numbers above 9,007,199,254,740,992 when they read them.

**Checked by.** `tools/schedules.py`

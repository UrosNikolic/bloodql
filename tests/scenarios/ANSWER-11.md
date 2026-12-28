# ANSWER-11 A long error, whole and with its advice

**Steps.** In a query on Convex, call a function with an argument of the wrong type. On PostgreSQL, select a column with a letter wrong, such as `naem`. Run a statement whose error is longer than two lines, in a narrow window too. Press Copy beside the error. Run several statements of which the last one fails.

**Expected.** The first line stands in red above the place of the answer. What has no room there stands below it, with every line, and so does the advice of the database, such as `Perhaps you meant to reference the column "people.name"`. A short error stays a single line. Copy takes all of it. The next query that works takes the space back.

**Why it exists.** Only two lines had room, so the rest was cut off, and the advice of a database was never shown.

**Checked by.** `app/answers.blood`, and by hand for the window

# COPY-03 Cells are written for other programs without losing anything

**Steps.** Write down rows with a 16 digit number, quotes, a comma, a backslash, a bar, an accent, a line break, an empty text, null, a yes or no and JSON, as CSV, JSON, Markdown, SQL insert and a list for `in`.

**Expected.** Numbers keep every digit and have no quotes in JSON and SQL. JSON inside stays JSON. Null and empty text stay different in CSV, JSON and SQL. A list holds every value once and no null.

**Checked by.** `app/copies.blood`

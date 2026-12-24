# DEEP-03 A link says what it opens and waits

**Steps.** Follow `bloodql://open?connection=Shop&table=orders&filter=total%20%3E%20500`, with the app closed and on a Mac also with it open.

**Expected.** A question names the table, the connection by your own name for it, its label and the filter. The database is not touched before Open. Then the table opens, the filter stands in its field with the cursor behind it, and only Enter there applies it.

**Why it exists.** A link from a stranger never runs a statement.

**Checked by.** `bin/measure`, and by hand on a Mac

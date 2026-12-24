# SAVED-10 A query runs on another connection

**Steps.** Choose Run on another connection from the menu of a query.

**Expected.** The connection changes, the query stays on screen, and its answer comes from the other database.

**Why it exists.** Changing the connection once always went to the data page, and nothing ran.

**Checked by.** `bin/measure`

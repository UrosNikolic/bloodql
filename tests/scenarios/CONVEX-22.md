# CONVEX-22 Stopping at any moment

**Steps.** Look up the tables, make a table, read a large one and drop the table again, and stop each of them earlier and later on its way. After every stop run two other statements.

**Expected.** Both answer as always. What was known about the tables stays until something newer is there.

**Why it exists.** A stop or a lost connection while the tables were looked up left the engine without any, and the next statement ended the app.

**Checked by.** `tools/convex.py stops`

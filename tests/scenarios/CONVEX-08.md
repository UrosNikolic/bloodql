# CONVEX-08 A query in JavaScript is told from SQL and read as one statement

**Steps.** On Convex, write `ctx.db.query("customers")` in the editor and run it. Then write a script of several lines with `const`, a comment, a text between backticks over two lines and a `return`. Run it with the caret in any line. Then make a mistake in the third line. Turn a line into a comment, tidy up, and ask for the plan.

**Expected.** The colours are those of JavaScript, the whole script runs as one statement, and the answer is a table with the types of Convex. The mistake is marked at its place. A comment begins with two slashes. Tidying up and the plan say that they are for SQL. SQL goes on as before, on Convex and on every other database.

**Checked by.** `app/script.blood`, `tools/convex.py`

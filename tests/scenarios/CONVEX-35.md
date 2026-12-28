# CONVEX-35 mistakes in a query are said in plain words

**Steps.** Ask for a field, a table and a function that are not there. Write a text between double quotes, the way JavaScript does.

**Expected.** It says which field, table or function is missing, in the words of Convex. A text between double quotes gets the advice to use single ones. A function of the project gets the advice to use call.

**Why it exists.** "no such column" are the words of the engine inside, and nobody with a Convex project has columns.

**Checked by.** `tools/convex.py`

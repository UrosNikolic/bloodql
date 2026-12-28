# CONVEX-09 A value to fill in knows what the function wants there

**Steps.** Open a function of a Convex project and press Run function. Look at the fields under the text, open the menu of each, fill in some of them and run it. Leave an optional one empty. Do the same with a function without arguments, one with an object inside, and one that has no validators.

**Expected.** Every argument has a field that says its type. The menu offers the words that the schema allows, true and false, and leaving an optional one out. What is empty and optional is not sent. Each value arrives with the type that the function wants, also numbers in texts and texts that look like numbers.

**Checked by.** `app/complete_convex.blood`, `tools/convex.py`

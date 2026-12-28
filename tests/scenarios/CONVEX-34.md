# CONVEX-34 an environment variable of several lines

**Steps.** Under Server, Variables, add a variable and paste a private key with its line ends. Open it, press Change, change one line, and press Return. Look at the value again, also from outside. Then press Change, type something, and press Escape twice.

**Expected.** The field grows with its lines. Shift Return makes a new line and Return sets the value. Convex has exactly the text that was pasted and typed, line ends included. The first Escape says that something typed would be lost, and the second one drops it.

**Why it exists.** Changing the value of a key put it on one line, and a server that reads it fails without a word.

**Checked by.** `app/longtext.blood`, by hand with `tools/convex.py` for the variables themselves

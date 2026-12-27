# CONVEX-13 Variables, backups, scheduled functions and pausing

**Steps.** Call `_convex:set_variable` with quotes and other letters in the value, then as a secret, then `_convex:remove_variable`. Schedule two functions and call `_convex:cancel_scheduled` with and without a name. Make a backup without files, wait for it and delete it. On a server of your own pause it, read a table, call a function and resume it.

**Expected.** Each does what it says, and the lists show it right away. A secret shows no value. Without a name nothing is cancelled. A connection that only reads refuses all of them, and one that asks does so first. While it is paused the tables can be read, and functions say why they do not run.

**Checked by.** `tools/convex.py`

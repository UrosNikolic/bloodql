# CONN-25 The list of connections stays where it is

**Steps.** Open the list of connections, close a folder and click the same place again.

**Expected.** The folder closes and opens. Nothing else moves under the pointer.

**Why it exists.** The sheet became shorter and moved, so the second click opened a database.

**Checked by.** `tools/measure.py`

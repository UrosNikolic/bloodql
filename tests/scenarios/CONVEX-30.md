# CONVEX-30 A deploy key that only reads

**Steps.** Connect with a deploy key that may view data and not write it. Look at tables, logs, health and variables. Try to edit a cell, add a row, import, delete, change a variable and pause the deployment. Then connect to the same deployment with a key that may do everything.

**Expected.** The window behaves like a connection that only reads, so nothing offers a change that Convex would refuse at the end. The saved connection keeps its own setting. SQL from the editor or from an agent that changes something says that the deploy key may not do this and which right it lacks. A key that may do everything is not held back, and neither is the key of a server of your own.

**Checked by.** `tools/convex.py`

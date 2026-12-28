# CONVEX-20 Rows follow the database by themselves

**Steps.**

1. Open a table of a Convex deployment. Beside its name stands how many rows it has, and `live`. So do `_storage` and `_scheduled_functions`.
2. Change, add and delete documents of it somewhere else, such as in the dashboard of Convex or by a function.
3. Scroll to the middle, pick a row, mark a block of cells, and let documents above it come and go.
4. Begin to edit a cell, open a menu, or leave an edit unsaved, and let the same document change elsewhere.
5. Let something change the table many times a second.
6. Cut the network for a minute, change something meanwhile, and connect again.
7. Go to another table, to Queries and back.
8. Hide personal data in the settings of the connection, and change a document elsewhere again.
9. Turn it off in Settings under Queries, or in the menu of the table.

**Expected.** Every change shows in well under a second, and what changed is lit for a moment. The row that was picked, the marked cells and the place on screen stay the same. Nothing moves while somebody types, has a menu open or adds a row, and it catches up afterwards. With personal data hidden it goes on in the same way. An unsaved edit stays, and saving it says that the document changed meanwhile. A busy table is read a few times a second at most, and never more than a tenth of the time. Without the network `live` goes away, and comes back with everything that was missed. Turned off, nothing is read and no line is open.

**Checked by.** `tools/convex.py` for what is heard, and by hand for the window

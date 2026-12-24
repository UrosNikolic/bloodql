# DEEP-05 A link to nothing opens nothing

**Steps.** Follow a link to a connection that is not saved, to a table that is not there, and one that is no link of ours. Follow one while the window is locked.

**Expected.** The first says which name is missing. The second opens the connection and says that it has no such table. The third only says that it cannot be read. Behind the lock nothing of the link is shown until the window is open again.

**Checked by.** `bin/measure`

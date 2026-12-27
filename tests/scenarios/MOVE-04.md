# MOVE-04 Tables that are there are filled the way somebody says

**Steps.** Copy the shop again into the same place. Then again with rows that are there updated. Ask for a table that does not exist, and once say no.

**Expected.** The first try is refused and changes nothing. A table without a key, whose rows nothing would refuse, does not get them a second time either. The second one leaves the counts as they are and brings deleted rows back. The table that does not exist is named. After a no there is nothing in the other database.

**Checked by.** `tools/several.py`

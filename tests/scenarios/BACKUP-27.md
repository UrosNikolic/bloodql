# BACKUP-27 An agent restores from a file that the server did not make

**Steps.** As an agent, restore a backup that is in the list of the server. Then ask for a file at a path of your own, such as one on another computer, and answer no.

**Expected.** The first asks once, before it restores. The second asks before the server even looks into the file, and after a no the server never opened it.

**Why it exists.** Looking into a file makes the server go to that place, also to another computer, with its own account.

**Checked by.** `tools/bak.py`

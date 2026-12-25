# FAR-02 Changing a file on another computer

**Steps.** Change rows over SSH, once with a change that finds no row, and once while a program on that computer is in the middle of its own change.

**Expected.** A change goes in as a whole or not at all. While the other program is busy it waits, then says that the database is locked, and works once the other is done.

**Why it exists.** A copy that is brought here and back would write over what the other program did.

**Checked by.** `tools/private.py far`

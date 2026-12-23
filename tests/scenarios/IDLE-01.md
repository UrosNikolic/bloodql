# IDLE-01 An idle app does nothing

**Steps.** Open the app and leave it alone for three seconds.

**Expected.** 0% processor use, and no new pictures drawn (S9).

**Why it exists.** A database client stays open all day. Waiting for the database once redrew the window every frame on Linux.

**Checked by.** `bin/measure`

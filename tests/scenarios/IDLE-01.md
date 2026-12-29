# IDLE-01 An idle app does nothing

**Steps.** Open the app and leave it alone for three seconds.

**Expected.** No more than 0.1% of one processor core, and no new pictures drawn (S9). The window library looks around once every two seconds, which takes about a millisecond.

**Why it exists.** A database client stays open all day. Waiting for the database once redrew the window every frame on Linux. Later a timer for slow rows still ran out after they had come, and drew the window once more.

**Checked by.** `bin/measure`

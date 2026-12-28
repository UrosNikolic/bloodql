# MEM-01 Idle memory is small

**Steps.** Open the app with one row and read its memory, graphics included.

**Expected.** 60 MB or less (S3). It is about 74 MB, so until the rest is found the check fails above 80 MB. Three pictures as large as the window are 18 MB of that.

**Why it exists.** Low memory is the reason to build this in Blood.

**Checked by.** `bin/measure`

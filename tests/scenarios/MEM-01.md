# MEM-01 Idle memory is small

**Steps.** Open the app with one row and read its memory, graphics included.

**Expected.** 60 MB or less (S3). Today it is about 99 MB, so until that is solved the check fails above 110 MB.

**Why it exists.** Low memory is the reason to build this in Blood.

**Checked by.** `bin/measure`

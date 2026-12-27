# SPACE-07 Copies of a SQL Server say how far they are

**Steps.** Open Space on the first server of an availability group, then on a copy. Stop a copy from following, and take one off the network

**Expected.** Each copy has a line that says whether it is up to date or how far behind it is. One that is paused or not connected says so and stands on top. On a copy the page tells about that copy alone

**Checked by.** `app/space.blood`, and by hand with two servers in one group

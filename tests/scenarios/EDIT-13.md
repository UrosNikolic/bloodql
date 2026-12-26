# EDIT-13 The review shows what differs in a long value

**Steps.** Change the last word of a long text, add to its end, take its end away, and change its first word. Open the review each time.

**Expected.** Now and After saving never look alike. When the difference would be cut off, both begin a few letters before it.

**Why it exists.** Two long texts with the same beginning were cut at the same letter, so the review showed the same words twice.

**Checked by.** `app/rows_tests.blood`

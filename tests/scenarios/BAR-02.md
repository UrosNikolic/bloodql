# BAR-02 The scrollbar never covers a value

**Steps.** Scroll a wide table fully to the right in a narrow window.

**Expected.** The last column is readable to its end, beside the scrollbar.

**Why it exists.** It once covered the last digits of created_at.

**Checked by.** `bin/measure`

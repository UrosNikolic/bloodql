# VIM-31 The filter gives the keys back

**Steps.** With Vim keys on, press / over the rows, type a filter and press Enter, then j twice. Press / again, then Escape and j.

**Expected.** The rows are filtered and the selection moves down two. Escape leaves the filter as it was, and j moves again.

**Checked by.** `bin/measure`

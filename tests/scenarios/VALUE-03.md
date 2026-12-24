# VALUE-03 scrolling a long JSON value

**Steps.** Open a JSON value that is longer than its window and turn the wheel over its lines, or move two fingers on a trackpad.

**Expected.** The lines move with it, and back again. The line cut by the upper edge is never drawn over the next one. A bar beside the lines shows the place and can be dragged.

**Why it exists.** Each line listened to the mouse for its menu, and the wheel stopped there instead of reaching the page.

**Checked by.** `tools/measure.py`

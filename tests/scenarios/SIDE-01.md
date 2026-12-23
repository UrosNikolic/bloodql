# SIDE-01 Wide tables scroll sideways

**Steps.** Make the window narrow and scroll sideways, on Wayland and on X11.

**Expected.** Headers and cells move together, and only columns on screen are drawn.

**Why it exists.** Blood does not send this on Linux without our patch.

**Checked by.** `bin/measure` and `bin/test`

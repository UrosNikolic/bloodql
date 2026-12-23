# ROW-02 Right-clicking a row selects it

**Steps.** Right-click any row, on Wayland and on X11.

**Expected.** The row under the pointer is highlighted.

**Why it exists.** It once selected the wrong row. Blood does not send right-clicks on Linux without our patch.

**Checked by.** `bin/measure`

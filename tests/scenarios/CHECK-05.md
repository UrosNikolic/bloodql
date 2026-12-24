# CHECK-05 Marks and row counts in the window

**Steps.** Open a query with a mistyped column and an update without a condition. Press F8 and Ctrl . (dot). Then run the update, press Escape, run it again and answer yes.

**Expected.** F8 goes to the mistyped word and says what is wrong. Ctrl . writes the right name. The update shows how many rows it changes and waits. Escape changes nothing, and the second time it runs.

**Checked by.** `bin/measure`

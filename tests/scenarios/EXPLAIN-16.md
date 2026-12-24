# EXPLAIN-16 Advice in the window

**Steps.** Measure a slow statement on PostgreSQL. Press Try it, then make the index for real and press Measure again. Turn to Before and back.

**Expected.** The panel beside the plan names the table that is read whole and shows the index. Try it says how many times faster it gets, and no index stays. After Measure again the panel compares both times, and Before shows the older plan.

**Checked by.** `bin/measure`

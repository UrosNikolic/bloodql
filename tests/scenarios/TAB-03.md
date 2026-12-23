# TAB-03 A slow query does not hold up another tab

**Steps.** Run something that takes four seconds, open a new tab and run something quick.

**Expected.** The quick one answers at once, and the slow one finishes behind it with a dot on its tab.

**Checked by.** `query_tabs` in `tools/measure.py`

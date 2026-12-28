# FILTER-17 A filter that is wrong can be cleared where it fails

**Steps.** Open a table and type a filter with a field that is not there, such as `statuss = 1`. Press Return. Choose Clear filter. Then lose the connection while a filter is on.

**Expected.** The message names the field, the filter stays so it can be fixed, and Clear filter stands beside Try again. It brings all rows back. After a lost connection there is no Clear filter, since the filter is not to blame.

**Checked by.** `tools/measure.py`

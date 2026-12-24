# SCROLL-06 every handler of the wheel belongs to an element

**Steps.** Look through the source for a handler that is written before the element it is meant for.

**Expected.** There is none.

**Why it exists.** The library ignores such a handler without a word, which is why three dialogs never scrolled.

**Checked by.** `tools/regression.py`

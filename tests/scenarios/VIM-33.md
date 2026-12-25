# VIM-33 Mistakes with ]d and [d

**Steps.** Turn Vim keys on, write a query with two names that do not exist, and press `]d`, `]d` and `[d`. Put a number in front.

**Expected.** The cursor goes to the next mistake or the one before, and what is wrong is shown under it. A number goes that many further. Nothing in the text changes.

**Checked by.** `app/vim_tests.blood` and `from_cell_and_mistakes` in `tools/measure.py`

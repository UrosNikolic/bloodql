# KEYS-10 The editor keeps the keyboard when the list is hidden

**Steps.** Write a query, hide the list on the left with a click on its button, and go on typing. Show it again the same way and type once more.

**Expected.** Both times the letters go into the query, where the caret blinks.

**Why it exists.** The button kept the keyboard while the caret still blinked in the text.

**Checked by.** `ends_of_a_field` in `tools/measure.py`

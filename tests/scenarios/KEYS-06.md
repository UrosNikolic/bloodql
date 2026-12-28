# KEYS-06 Tab into a field of several lines

**Steps.** On Convex, press New variable under Server, Variables. Type a name, press Tab and type a value. Press Tab again, and Shift Tab. Then edit a long text of any database in its own field.

**Expected.** The first Tab goes into the value, and what is typed lands there. The next one goes on to the buttons, and Shift Tab comes back. A screen reader finds the field with its name, its text and the caret.

**Why it exists.** The field was a stop only on paper. Tab went past it, and what was typed next was lost.

**Checked by.** `tools/regression.py`, `tools/convex_window.py`

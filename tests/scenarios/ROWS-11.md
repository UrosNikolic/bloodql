# ROWS-11 Tab walks through the row that is being changed

**Steps.** Press Add row, type a name, press Tab, leave the next field alone with another Tab, and type the one after it. Go back with Shift Tab. Press Tab in the last column. Then press Tab in a row without edits.

**Expected.** Tab keeps what was typed and goes to the next value, also when the one before was left as it is. Shift Tab goes the other way. Behind the last column, and in a row without edits, Tab goes on to the buttons, so the keyboard never gets stuck.

**Why it exists.** The second Tab left the table, and what was typed next landed on a button.

**Checked by.** `tools/measure.py`

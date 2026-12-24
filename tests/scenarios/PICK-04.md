# PICK-04 A fixed choice is picked from a list

**Steps.** Edit an enum column in Postgres and a true or false column. Use the arrows, type a few letters, press Return, and click one with the mouse. Type something that is no choice.

**Expected.** The list opens under the cell with the present choice marked. Typing leaves those that fit. Return takes the marked one. What is no choice is refused with the ones there are.

**Checked by.** `tools/measure.py`

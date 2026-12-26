# EDIT-16 Ctrl Z takes back changes to tables too

**Steps.** Change a value, then delete a rule of the same table under Structure. Press Ctrl Z, Ctrl Shift Z, and Ctrl Z twice. Do both again and press Ctrl Z in the diagram.

**Expected.** The rule comes back first and the value after it, each with one press, and a message names the table. It works in the diagram as well.

**Checked by.** `tools/measure.py`, shape_back

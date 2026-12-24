# TALK-16 A wrong query is corrected

**Steps.** Ask for a number per week while the model first uses a column that does not exist.

**Expected.** The database refuses it, the model corrects it, and only the right query is shown.

**Checked by.** `bin/measure`

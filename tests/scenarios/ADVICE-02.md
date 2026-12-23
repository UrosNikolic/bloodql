# ADVICE-02 A suggestion can be followed where it stands

**Steps.** In a table with a link that has no index and many deleted rows, press Add index beside the first suggestion and save. Then press Vacuum beside the other and run it.

**Expected.** The index form opens with its name and columns filled in, and the server has the index. The vacuum waits for a yes and then runs.

**Checked by.** `bin/measure`

# LIST-02 The tables show before the server answers

**Steps.** Open a saved connection once and close BloodQL. Drop a table, make it again with other columns, and add a new one. Slow the server down until it says nothing, open the connection and pick the table that was made again. Let the server answer.

**Expected.** The list of the last time shows at once, and the picked table waits for its rows. When the server answers, the list is the new one and the picked table opens with its new columns. What is kept is readable by its owner only, holds no password, and goes away with the connection.

**Checked by.** `kept_list` in `tools/measure.py`

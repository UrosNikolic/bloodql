# COPY-05 Rows are copied as updates

**Steps.** Write two rows of a table with a key of two columns as `update` statements, with quotes, nulls and a large number in them. Do the same without a key.

**Expected.** Each statement sets the selected columns and finds its row by the whole key. Without a key nothing is written.

**Checked by.** `app/copies.blood`

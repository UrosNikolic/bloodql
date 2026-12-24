# TYPE-01 Typing in a very long query

**Steps.** Open a query of 10,000 lines on a database with 300 tables. Type a statement at its start, and one at its end.

**Expected.** The picture with a letter is handed to the screen within 16 ms of the key, for at least 19 of 20 letters.

**Why it exists.** The plan promises it as S6, and suggestions, colours and warnings all look at the text after every key.

**Checked by.** `bin/measure`

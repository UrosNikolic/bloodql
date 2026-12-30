# DUCK-08 Every type is edited in the window and finds its row again without a key

**Steps.** Change one value of every type of DuckDB, lists, structs, maps and unions too, in a table without a key.

**Expected.** The new value is saved as typed, and the same row is found again the next time.

**Checked by.** `app/duck_hand_tests.blood`, on files in the lab folder.

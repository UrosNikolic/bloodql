# DUCK-27 The form tests a DuckDB file, and brings the engine

**Steps.** Test a good file, an empty one, a text file, a missing one and a folder. Do the same without the engine.

**Expected.** Good files say their version and tables. The others say in plain words what they are. Without the engine there is a button that brings it, and the test goes on by itself.

**Checked by.** `app/duck_hand_tests.blood`, on files in the lab folder.

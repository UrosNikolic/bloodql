# MAP-29 A guess is kept or removed

**Steps.** Pick a table with guessed links. Press Keep on one and Remove on another. Undo the last one. Close BloodQL and open it again. Turn guessing off in Settings.

**Expected.** A kept link becomes a full line, a removed one goes and does not come back, and Undo brings it back. Tables stay where they are. It is all remembered. Without guessing only the kept ones are left.

**Checked by.** `app/guess_tests.blood`, `tools/measure.py`

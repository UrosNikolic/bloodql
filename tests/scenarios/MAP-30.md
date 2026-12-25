# MAP-30 Joins use guesses, and say so

**Steps.** Pick two tables that only a guess connects and press Join them. Do the same with two that a foreign key connects over a longer way.

**Expected.** The join is written and says how many of its links are guessed. Where foreign keys lead there, they are used.

**Checked by.** `app/guess_tests.blood`, `tools/measure.py`

# VALUE-06 Chinese, Japanese and Korean texts stay inside their window and column

**Steps.**

1. Open a table with long texts in Japanese, some with pictures such as 🩸 between the words.
2. Open such a value with Space, and scroll through it.
3. Double-click the edge of its column.

**Expected.** Every line ends inside the window and goes on below, and nothing is left out. The column becomes as wide as its longest text.

**Why it exists.** Such letters take the room of two, but were counted as one, so long lines ran out of the window and were cut there.

**Checked by.** `app/value.blood`, and by hand

# VALUE-05 changing a text of several lines

**Steps.** Open a value with several lines, press Edit, and change one line in the middle. Paste two more lines, press Return for a new one, take some of it back, and press Done. Review and save. Do the same with JSON on one line, with JSON that has lines of its own, with a text whose lines end the way Windows ends them, and with one that has tabs and letters of other alphabets. Press Escape after typing something.

**Expected.** Only what was typed is different, so every other line end, tab and space is as it was. JSON on one line is laid out for typing and is stored on one line again. A key such as JSON checks its value before it is kept. Escape asks once before something typed is lost. Nothing is changed when nothing was typed.

**Why it exists.** Such values could only be read, and a field of one line turned their line ends into spaces.

**Checked by.** `app/longtext.blood`, `tools/measure.py`

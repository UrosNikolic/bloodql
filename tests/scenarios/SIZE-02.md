# SIZE-02 Texts are whole at every size

**Steps.** On Linux set the size of the text to 90, 110, 125 and 140 percent and open the help, an answer of the assistant, a long error and a review of edits.

**Expected.** No line loses its last letters. Lines break where they do at 100 percent.

**Why it exists.** The letters were rounded up to the next quarter of a pixel, so at 125 percent whole lines of the help ended in dots.

**Checked by.** `tools/letters.c`, which `tools/regression.py` runs

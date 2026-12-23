# BOARD-02 A mistake in a board says what is wrong and where

**Steps.** Read boards with a missing bracket, quote or name. Then cut one board at every byte and replace every byte with signs that mean something, and nest five thousand brackets.

**Expected.** The message names the place. Nothing crashes.

**Why it exists.** People type boards by hand, so most of the time they are half finished.

**Checked by.** `app/board.blood`

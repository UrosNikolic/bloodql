# KEYS-11 Typing works when the keyboard layout comes without its ending

**Steps.** Open the app on COSMIC, click the search and type. Do the same in the window of a new connection, and press a few shortcuts.

**Expected.** Every key does what it does elsewhere.

**Why it exists.** COSMIC 1.12 gives the length of the layout without the NUL that ends it. The whole layout was refused, so no field took any text and no shortcut worked (#174).

**Checked by.** `tools/measure.py`, with `tools/short_layout.c` in the place of COSMIC.

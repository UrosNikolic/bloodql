# VIM-36 Own keys, one line after another

**Steps.** Turn Vim keys on in Settings, type a key of your own into the first line, press Enter and type a second one.

**Expected.** Enter goes on to the next line, and both are in the file.

**Why it exists.** Up to 0.9.14 Enter did nothing there.

**Checked by.** `tools/measure.py`, own_vim_keys

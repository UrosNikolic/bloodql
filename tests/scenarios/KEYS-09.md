# KEYS-09 One press counts once

**Steps.** Press Ctrl Shift N and let go at once, while the app is held still for a second in the middle of it. Do the same at several moments.

**Expected.** One window opens. A key that is really held down goes on repeating.

**Why it exists.** On a busy computer the app repeated a key that was up again already, because it had not read that yet. One press opened two windows.

**Checked by.** `tools/measure.py`

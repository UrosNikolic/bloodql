# SCROLL-07 a page that gets shorter is never left blank

**Steps.** Open the structure of a long table and scroll to its end. Open a short table. Do the same with a list that gets shorter while it is scrolled to its end, and with one that then fits as a whole.

**Expected.** The short table shows from its beginning. A list that gets shorter shows its new end, one that fits shows all of itself, and other lists stay where they are.

**Why it exists.** The toolkit kept the old place, so the page of the short table was empty until the wheel was turned.

**Checked by.** `tools/measure.py`, `pkg/ui/scroll_phase_tests.blood`

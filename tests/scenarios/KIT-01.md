# KIT-01 The interface library keeps its promises

**Steps.** Run the tests that come with the interface library, with our patches in it.

**Expected.** All pass, apart from the five that need a Mac or its fonts and fail without our patches as well. Among them, a press by a screen reader never lands on what took the place of a control since it was drawn, the ring of the focus is whole where nothing cuts it, and the caret finds a place of its own between Arabic letters that join.

**Why it exists.** Our patches had broken 22 of these tests. The list of failures left them out, so nobody saw it.

**Checked by.** `library_checks` in `tools/regression.py`

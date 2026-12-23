# BOARD-38 Markup in a board stays text

**Steps.** Put a script and a picture that fails to load into the name of a tile and into the rows, then export the board as HTML.

**Expected.** They are words in the report. It has no script and loads nothing.

**Why it exists.** A report is opened in a browser, often by somebody else.

**Checked by.** `tools/stranger.py`

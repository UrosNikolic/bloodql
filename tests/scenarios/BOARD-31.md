# BOARD-31 A board and a tile are saved as files

**Steps.** Press Export and choose PDF. Point at a tile, press its button and choose CSV. Let an agent save the same board twice, and one with a name that is a path.

**Expected.** The files are in the folder for downloads, and the app says where. The second one gets a number and never replaces the first. The PDF opens elsewhere, its words can be found, and only the letters it uses are inside.

**Why it exists.** Most people who read a board never open the app.

**Checked by.** `tools/measure.py`, `app/agents.blood` and `app/board_tests.blood`

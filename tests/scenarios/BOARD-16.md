# BOARD-16 A picked country narrows every tile

**Steps.** Open a board with filters, open the choices of one and pick a country. Open them again and press Escape.

**Expected.** Every tile that uses the filter shows only that country. Escape closes the choices and changes nothing.

**Why it exists.** One pick should answer a question for the whole board.

**Checked by.** `tools/measure.py`

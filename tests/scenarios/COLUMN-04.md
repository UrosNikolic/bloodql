# COLUMN-04 A column is moved by dragging its header

**Steps.** Drag a header to another place. Hold it at the edge of the table. Let go where it came from. Click a header without moving.

**Expected.** The name follows the pointer and a line shows where it would go, also through the rows. At the edge the table scrolls along, faster the closer the pointer is to it. Letting go at the old place changes nothing. A click without moving sorts.

**Checked by.** `tools/measure.py`

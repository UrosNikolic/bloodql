# PANEL-01 Panels as wide as you like

**Steps.** Drag the gap right of the sidebar, far to both sides. Open a row with Ctrl I and drag the left edge of its panel. Do the same with the panel of a table in the diagram, and with the assistant open. Make the window narrow afterwards. Use Ctrl K for wider, narrower and the usual widths. Let an agent set `side_wide`. Press Escape in the rows while the panel of a row is open.

**Expected.** The edge stays under the pointer, and the pointer shows that it can be dragged. Names in the sidebar use the new room. Menus, the choice of a value and completions still open where they belong. In a narrow window the page keeps enough room, and the chosen width returns in a wide one. Escape closes the panel of the row, after a block of marked cells is let go.

**Checked by.** `app/panels.blood`, `tools/measure.py`

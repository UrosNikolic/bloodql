# MAP-37 Arranging, lining up and pinning

**Steps.** Arrange the diagram by links, by name and by size, twice each. Select several tables and align them by each edge, then give them the same room across and down. Undo each of it. Pin a table with its right click menu and arrange again. Drag a table until its edge is nearly in line with another one.

**Expected.** The same choice always gives the same places, and no two tables lie on each other. By size puts the largest first in every schema. A pinned table shows a pin and stays where it is, and the others keep clear of it. A dragged table snaps into line and a thin line shows with what. Undo puts everything back, and the places are there after a restart.

**Checked by.** `app/spots.blood` and `arranging_tables` in `tools/measure.py`

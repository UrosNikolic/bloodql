# MAP-44 A line back to the same table is inside the picture

**Steps.** Open Schema on a database where the table furthest to the right points at itself, or at one right above or below it. Fit everything into the window, and save the diagram as a picture.

**Expected.** The whole line shows, in the window and in the picture. Only tables of the database are drawn, and none of BloodQL's own lists, which on Convex start with `_convex_`.

**Checked by.** `app/diagram.blood`, by hand for the lists

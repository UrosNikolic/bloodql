# MAP-41 Two schemas in one diagram

**Steps.** Compare a database with another one and choose Show in the diagram. Do it for two schemas of one database as well. Click a table that differs. Choose Only what differs, save a picture, and close it. Do it with hundreds of tables, in a small window and in the light theme.

**Expected.** Tables of both sides are there. New ones are green, removed ones red and changed ones yellow, near and far, with their links. Columns are marked the same way, and a type says what it was. The marks agree with the list on the Compare page. With many tables only those that differ are shown first. Nothing changes in either database, and the diagram comes back as it was.

**Checked by.** `app/contrast.blood` and `comparing_in_the_diagram` in `tools/measure.py`

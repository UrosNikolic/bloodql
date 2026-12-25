# MAP-40 Groups, colours and notes in the diagram

**Steps.** Select tables that stand next to each other and choose Group, then some with others between them. Type a name, change the colour, drag the name, double click it, add and take out a table, ungroup and undo. Right click empty ground, write a long note, drag it, edit it, delete it and undo. Rename a table that has both. Show only some tables, save that as a view with its own notes, and go between it and the whole diagram. Start the app again. Save the diagram as SVG, PNG and PDF. Do it in a small window, in the light theme and with hundreds of tables.

**Expected.** Tables of a group stand together on coloured ground and move together. When others stand between them, only their headings are coloured. A note goes where its table goes, also after arranging. A new note is never behind a message. Everything is there after a restart, in the view it was made in, and in the pictures. Nothing changes in the database, so it works with a read-only connection.

**Checked by.** `app/stickers.blood` and `marking_diagrams` in `tools/measure.py`

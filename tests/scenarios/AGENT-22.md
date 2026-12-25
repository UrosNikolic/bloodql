# AGENT-22 An agent marks the diagram

**Steps.** With the diagram open, let an agent put scattered tables into a group and a note on a table with mark_diagram. Let it name a table that is not there, read the diagram as text, and take both away again.

**Expected.** The window shows the group and the note right away and says that an agent did it. The tables come together. get_diagram has both in words, and in its pictures. A name that is not there is refused. The connection needs no right to write.

**Checked by.** `app/agents.blood` and `marking_diagrams` in `tools/measure.py`

# AGENT-20 An agent tidies up what is saved

**Steps.** Let an agent delete a query, rename a board, move a query into a folder, delete a theme and remove a connection. Allow each of them in the window, and deny one.

**Expected.** The window shows what would go, and does it only after Allow once, the same way as a click there. A deletion can be undone at once and is in the list of deleted queries. A no changes nothing. Schedules follow a new name.

**Checked by.** `an_agent_tidies` in `tools/measure.py`

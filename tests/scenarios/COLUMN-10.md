# COLUMN-10 An agent arranges the columns of a table

**Steps.** Let an agent call arrange_columns with first, hide, show, freeze and reset, while the table is open and while it is not.

**Expected.** The open window follows and says so. Names that do not exist are refused by name, hiding everything is refused, and an agent that may not use the connection gets nothing.

**Checked by.** `app/agents.blood`, `tools/measure.py`

# DEEP-04 A table gives its link

**Steps.** Right-click a table and choose Copy link, once with a filter applied. Paste it into another window of the app, or let an agent call `make_link`.

**Expected.** The link has the connection, the table with its schema, and the filter. Agents may only make links for connections they may use.

**Checked by.** `bin/measure` and `tools/measure.py`

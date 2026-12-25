# PANEL-03 Without the sidebar

**Steps.** Connect to a production database and press Ctrl B. Look at the rows, a query, the diagram and the boards. Click the name in the top bar and choose another database. Begin a transaction by hand, change something and close the tab.

**Expected.** The name and the label of the database stand in the top bar on every page, in red for production, and a click on them switches the database. The question whether to commit says that it is production.

**Why it exists.** With the sidebar hidden, nothing on screen said which database was open.

**Checked by.** `tools/measure.py`

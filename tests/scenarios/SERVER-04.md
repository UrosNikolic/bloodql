# SERVER-04 The server page in the window

**Steps.** Open Server with Ctrl 5. Sort by runs, search, open a statement, open it as a query, and come back. Choose From now on. Go to Running now while another session holds a row, stop the one that waits, and end the one that holds it. Do it in a narrow window too.

**Expected.** The first list is there at once. The open statement shows its share, its plan advice and its numbers. Its values become names to fill in. Running now renews itself every two seconds. Ending a session takes a second click. Every action says that it is done.

**Checked by.** `tools/measure.py`, check `server_page`

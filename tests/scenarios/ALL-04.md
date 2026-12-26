# ALL-04 The server goes away while rows are read

**Steps.** With an edit waiting, let the server vanish for three seconds while the table is read again. Do nothing. Do it on Postgres and MySQL.

**Expected.** The window says what happened and keeps it on screen without flickering. As soon as the server answers, the rows come by themselves. The edit still waits and can be saved.

**Checked by.** `server_away` in `tools/measure.py`

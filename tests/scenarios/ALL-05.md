# ALL-05 The connection breaks between Save and its answer

**Steps.** Put a line between the app and the server that breaks when the save is confirmed, once after the server got it and once before. Leave the server unreachable for three seconds. Do it on Postgres and MySQL.

**Expected.** The window says that the connection was lost and that it looks what arrived, and does not guess. When the server is back, it says that everything was saved and the edits are gone, or that nothing was saved and the edits still wait. Saving again works. Postgres is asked for the transaction by its number, and the others for the rows themselves. "Stop looking" ends the wait.

**Checked by.** `tools/measure.py`, `app/fate_tests.blood` and `app/edits.blood`

# CONN-40 The folder in a field that takes a file

**Steps.** Set up a SQLite connection by hand and press the folder in Database file. Choose a file. Press the folder again, and leave the form with Back while the window of the system is open. Export a table, choose where to save, and close BloodQL while that window is open.

**Expected.** The path of the chosen file stands in the field. The window of the system goes with the form, and BloodQL goes on. The one for saving starts with the folder and the name that stand in the field, and goes when BloodQL is closed.

**Checked by.** `tools/picking.py`

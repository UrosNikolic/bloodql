# WINDOW-04 Windows return

**Steps.** Open three windows at different places, quit and start again. Do it after a crash, with a connection that is gone, with one that locks, and with a second BloodQL running. Choose under Settings, Look that the connections show first.

**Expected.** Every window is back at its place, in its size and with its tabs. A connection that is gone or locks does not open by itself. The second app leaves the file alone. With the other setting only the list of connections shows.

**Checked by.** `app/windows_tests.blood`, `tools/measure.py`

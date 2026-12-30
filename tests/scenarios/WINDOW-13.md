# WINDOW-13 Double-clicking the top bar expands the window and brings it back

**Steps.** On a Mac and on Linux with Wayland and X11, resize a BloodQL window so it takes up part of the screen. Click the empty space in the top bar once. Double-click it, pause, then double-click it again. Try a query tab and the sidebar button too.

**Expected.** A single click leaves the window alone. The first double-click expands it without entering full screen. The second restores its size. The tab and button keep their usual actions. Other windows stay where they are.

**Checked by.** `app/windows_tests.blood` checks which clicks ask for zoom. `tools/measure.py` clicks in a real window on Wayland and X11 and reads its size, with `tools/floating.py` as a desktop that can expand one. On a Mac by hand.

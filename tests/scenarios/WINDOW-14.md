# WINDOW-14 A desktop without title bars can still move, resize and close the window

**Steps.** On GNOME with Wayland, or another desktop that leaves the title bar to the app, open BloodQL. Drag the empty part of the top bar. Click it once, right-click it and double-click it. Drag the edges and corners of the window. Use the buttons at the right end of the top bar. Do the same while a locked database waits for its password. Then open it on a desktop that does draw a title bar, such as KDE or Hyprland.

**Expected.** The window follows the pointer. A single click does nothing, and a right click opens the menu of the desktop for the window. The pointer changes over an edge, and dragging there changes the size. Minimize, Maximize and Close do that, and Maximize becomes Restore while the window is large. Tabs, buttons and the page keep their own clicks. Where the desktop draws a title bar, there are no second buttons.

**Why it exists.** On Fedora with GNOME the window could not be moved at all, and had no button to close it.

**Checked by.** `tools/measure.py` with `tools/floating.py` as a desktop without title bars. On GNOME by hand.

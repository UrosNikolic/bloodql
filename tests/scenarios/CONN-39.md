# CONN-39 Opening a database file from the window of the system

**Steps.** On a desktop without a portal, press Add a database and then Open a file. Start the portal and press it again. Leave the window, then choose a SQLite file in a folder with a space and an accent, a SQLite file without an ending, and a text file.

**Expected.** Without a portal BloodQL says so, and the path can still be typed. With it the window of the system opens. Leaving it changes nothing. Both databases open and are saved once each, and the list of connections goes away. The text file is refused by its name, and the list stays open for another choice.

**Why it exists.** A database file could only be opened by typing its path. The first version left the list of connections on top of the database that had just been opened.

**Checked by.** `tools/picking.py`, with the real portal on a bus and a screen of their own

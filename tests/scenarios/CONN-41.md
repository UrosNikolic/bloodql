# CONN-41 Picking files in the window of a Mac

**Steps.** On a Mac, press Add a database and then Open a file. Leave the window with Escape. Open it again and choose a SQLite file in a folder with a space and an accent, then a text file. Choose a file with the folder in Database file, and leave the form while the window is open. Export a table and choose where to save. Open both databases from Finder.

**Expected.** The Mac's own window opens every time. Leaving it changes nothing. The database opens and is saved once, also when it comes from Finder later, and the text file is refused by its name. The path stands in the field with its accent as one letter, the way a person types it, the window goes with its form, and the one for saving starts with the name that stands in the field.

**Checked by.** `tools/picking_mac.py` with `tools/hands_mac.c`, on GitHub's Mac, with buttons pressed by their names

# CONVEX-19 Files go into the storage and come back whole

**Steps.**

1. Open `_storage`, choose Add file and pick a picture, an empty file, a file of 40 MB and one with a quote and an umlaut in its name.
2. Right-click a row and choose Download the file. Do it twice.
3. Do the same on a field that links to a file.
4. Stop a large download in the middle, and quit while another one goes on.
5. On Server, Backups, download a backup.
6. Let an agent try to save or add a file.

**Expected.** Convex has the right type, size and checksum of each file, and what comes back is the same to the byte. A second copy gets a number, and no file is ever written over. Nothing half finished stays behind. The backup is the file that Convex made. Agents are refused.

**Checked by.** `tools/convex.py`, `app/parcels.blood` and by hand

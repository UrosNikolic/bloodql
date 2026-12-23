# BOARD-29 A CSV says exactly what the tile knows, and names are safe

**Steps.** Save rows with commas, quotes, line breaks, large numbers, fractions, empty cells and letters from other scripts. Save files whose name has a path in it.

**Expected.** Every spreadsheet reads the same values back. A name never leaves the folder.

**Why it exists.** Numbers that change on the way out are worse than no export.

**Checked by.** `app/exports.blood`

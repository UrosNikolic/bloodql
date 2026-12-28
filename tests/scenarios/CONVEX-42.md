# CONVEX-42 A stored file opens from its row

**Steps.** Open `_storage` and choose Open the file in the menu of a picture, a PDF and a text. Do the same with a cell of another table that holds the id of a file. Then look at the menu of a file with the type `text/html`, `image/svg+xml` or `application/zip`. Export rows as CSV and press Open on the card.

**Expected.** The file is fetched into the downloads, and the program that this computer uses for such files shows it. Opening it again does not fetch it twice. A web page, an SVG and everything else that could run or is only a container can be downloaded and is not opened. A connection that never gives its data away refuses this like a download.

**Why it exists.** To see a picture somebody had to download it, find it and open it.

**Checked by.** CONVEX-42, by hand

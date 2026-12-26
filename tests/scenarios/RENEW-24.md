# RENEW-24 The same on a Mac

**Steps.** Install the early copy on a Mac with the line for the terminal, let it update, and open it again.

**Expected.** The bundle has its own name and identity before and after the update, and its signature is whole each time.

**Why it exists.** A Mac tells apps apart by their bundle, and a changed bundle with an old signature does not open.

**Checked by.** `tools/updates_mac.py` on GitHub's Mac

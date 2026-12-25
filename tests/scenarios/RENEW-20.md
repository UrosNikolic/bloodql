# RENEW-20 A package of one system leaves updates to that system

**Steps.** Open an app that came as a .deb, .rpm or AppImage while a newer version is out. Do the same with one that a package manager looks after.

**Expected.** The first shows the button with the new version, and it leads to the download page. Nothing is fetched. The second never asks anybody, and Settings say that the package manager keeps it up to date.

**Why it exists.** An app that changes files of the system's package manager breaks its next update.

**Checked by.** `tools/updates.py`

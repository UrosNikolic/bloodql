# INSTALL-02 The AppImage is one file that runs

**Steps.** Put the AppImage into a folder with a space in its name and start it, once as an agent does and once with a window.

**Expected.** It runs without being unpacked, the window opens, and it needs nothing from FUSE 2.

**Checked by.** `tools/appimage.py` in `.github/workflows/packages.yml`

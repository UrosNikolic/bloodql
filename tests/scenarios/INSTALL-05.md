# INSTALL-05 Homebrew installs the app

**Steps.** Install the recipe on a Mac from a list of its own, start the app, ask it for the command that agents start, and remove it.

**Expected.** Homebrew has no complaint about the recipe. The app is whole, the Mac does not block it, and it leaves new versions to Homebrew. The command stays the same after an upgrade.

**Checked by.** `tools/brew.py` in `.github/workflows/packages.yml`, and `app/db.blood`

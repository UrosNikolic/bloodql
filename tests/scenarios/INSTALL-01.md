# INSTALL-01 Every kind of Linux installs its package

**Steps.** Install the .deb on Ubuntu 22.04 and 24.04 and on Debian 12 and 13, the .rpm on Fedora and openSUSE, and the recipe on Arch. Start the program from a terminal and as an agent does, look at the entry in the menu, and remove the package.

**Expected.** The system brings every library by itself. The program says its version and answers the agent. Nothing is left after removing it. When a server of openSUSE hands out a list without a library every desktop has, the check asks up to three times and says which library was missing.

On Arch the recipe names everything the program needs, also what a fresh system does not have.

**Checked by.** `tools/installs.py` in `.github/workflows/packages.yml`

# INSTALL-01 Every kind of Linux installs its package

**Steps.** Install the .deb on Ubuntu 22.04 and 24.04 and on Debian 12 and 13, the .rpm on Fedora, openSUSE Leap 16 and Tumbleweed, and the recipe on Arch. Start the program from a terminal and as an agent does, open an encrypted line with a saved query, look at the entry in the menu, and remove the package.

**Expected.** The system brings every library by itself. The program says its version and answers the agent. The encrypted line opens beside the OpenSSL settings of the system, and beside ones that turn on nothing the app has (#175). Nothing is left after removing it. When a server of openSUSE hands out a list without a library every desktop has, the check asks up to three times and says which library was missing.

On Arch the recipe names everything the program needs, also what a fresh system does not have.

**Checked by.** `tools/installs.py` in `.github/workflows/packages.yml`

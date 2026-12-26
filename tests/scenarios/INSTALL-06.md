# INSTALL-06 Nix installs the app and NixOS runs it

**Steps.** Build the flake, ask the program for its version and talk to it as an agent does. Then start a NixOS with the package installed, look at the entry in the menu and open the app.

**Expected.** Every library is found. The program says its version and answers the agent. On NixOS the entry and the icon are in the menu, and the window opens and draws.

**Why it exists.** NixOS has no libraries in the usual places, so the program that runs on every other Linux does not start there by itself.

**Checked by.** `nix/checks.nix` in `.github/workflows/nix.yml`

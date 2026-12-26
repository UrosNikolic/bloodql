# When something goes wrong

## The database says no

The message says what happened and what to try. Test in the settings of the connection goes through every step, from the name of the server to the password, and shows where it stops.

## Updates

BloodQL looks for one by itself. Update ready appears at the top, and one click restarts into it with everything where you left it. Settings under Updates goes back to the version before. Installed from a .deb, an .rpm or an AppImage, it says when a new version is out and takes you to it. Homebrew, the AUR and Nix bring it themselves.

## Early versions

`curl -fsSL https://bloodql.com/install.sh | sh -s preview` installs BloodQL Preview beside the one you have. It gets new versions first, with its own settings, its own line in the menu and `bloodql-preview` in the terminal. Choose Import from another app in it to bring your databases and their passwords over. The finished one stays exactly as it is.

## Tell us

Write to github.com/UrosNikolic/bloodql/issues. Say what you did and what you saw. No account is needed to use BloodQL, and it never sends anything about you or your data.

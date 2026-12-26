# When something goes wrong

## The database says no

The message says what happened and what to try. Test in the settings of the connection goes through every step, from the name of the server to the password, and shows where it stops.

## Updates

BloodQL looks for one by itself. Update ready appears at the top, and one click restarts into it with everything where you left it. Settings under Updates goes back to the version before. Installed from a .deb, an .rpm or an AppImage, it says when a new version is out and takes you to it. Homebrew, the AUR and Nix bring it themselves.

## What we get to see

Almost nothing, and nothing about you. There is no account and no tracking, and your databases, your queries and what you click never reach us.

The only thing BloodQL asks our server is whether there is a newer version. Three things go with that question. They are the version you have, whether it runs on a Mac or on Linux, and whether this is your first check today, this month or ever. That last one lets us count how many people use BloodQL without knowing who they are. There is no ID in it, and nothing that could lead back to you.

We do not collect your IP address. The internet cannot answer without one, so Cloudflare, which runs our server, sees it and keeps it in its own traffic statistics for about a month, as it does for every website it serves. What we count has no address in it.

To send not even that, open Settings, then Updates, and turn it off. The code for all of this is open, in `app/renewing.blood`.

## Early versions

`curl -fsSL https://bloodql.com/install.sh | sh -s preview` installs BloodQL Preview beside the one you have. It gets new versions first, with its own settings, its own line in the menu and `bloodql-preview` in the terminal. Choose Import from another app in it to bring your databases and their passwords over. The finished one stays exactly as it is.

## Tell us

Write to github.com/UrosNikolic/bloodql/issues. Say what you did and what you saw. No account is needed to use BloodQL.

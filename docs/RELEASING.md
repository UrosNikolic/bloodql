# Releasing a version

1. Set `VERSION` in `app/news.blood` and write what is new in `docs/releases/VERSION.md`, one point on each line that begins with a dash.
2. Run `bin/regression`. Everything has to pass. Run `tools/d1.py` as well, which needs a token for a D1 database that is only for tests. With `BLOODQL_CONVEX` set the regression also runs `tools/convex.py`. Run that one twice, on a server of your own and on a deployment in the cloud, both only for tests.
3. Merge, then tag it with `git tag v1.2.0 && git push origin v1.2.0`. GitHub builds the packages for Linux and for a Mac.
4. Run `bin/release publish`. It fetches those packages, puts them into the bucket, and signs the list last. From then on every app offers the update.
5. Run `python3 tools/brew.py --tap ~/Projects/homebrew-tap`. It writes the version that is out into the recipe for Homebrew, and GitHub installs it on a Mac to see that it works.
6. Run `python3 tools/nix.py`. It writes the version that is out into `nix/release.json`. Open a pull request with it, together with the report, and GitHub opens that version on a NixOS before it is merged.

A version with a dash, such as `1.2.0-preview.1`, only goes to people who chose Preview, and to the BloodQL Preview that `curl -fsSL https://bloodql.com/install.sh | sh -s preview` installs beside the finished one. A finished version reaches them as well. `packaging/install.sh` is what the website serves, so a change to it goes there too.

If a version turns out to be bad, run `bin/release back 1.1.0`. Whoever has the bad one goes back by itself. Steps 5 and 6 again bring Homebrew and Nix back too.

The files of a version never change. A mistake gets a new number.

## The key

The app only believes a list that was signed with one key. It is in `~/.config/bloodql-release/key.pem` on the computer that releases, and nowhere else. Keep a copy somewhere safe. Without it no app that is out there would take an update again, and everybody would have to download the next version by hand. Whoever gets hold of it can send updates to everybody.

## Trying it out

`tools/updates.py` updates a real package from a server on this computer. `bin/release publish --local FOLDER --files build/release` fills a stand-in of the bucket that `wrangler dev --persist-to FOLDER` serves.

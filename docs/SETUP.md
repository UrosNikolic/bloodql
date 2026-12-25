# Setup

```sh
git clone https://github.com/UrosNikolic/bloodql && cd bloodql
bin/setup   # once, and again after pulling
bin/run     # builds and opens the app
```

Setup fetches Blood 0.0.19 into the project folder, so you do not install it yourself, and nothing goes into your system. If something is missing, it stops and names it.

## macOS

It takes Apple Silicon, macOS 15 or newer and Xcode's command line tools.

```sh
xcode-select --install
```

`bin/run` makes `build/BloodQL.app`, which you can also double-click or drag to Applications.

## Linux

It takes x86-64, clang, Rust, Perl, make, bison and flex, plus the usual desktop libraries (Wayland, XCB, xkbcommon, HarfBuzz, FreeType, Fontconfig, Vulkan).

## Your old connections

The start page pulls over the connections you have in TablePlus, DBeaver, DataGrip, DBX or pgAdmin.

## Tests

```sh
bin/test        # unit tests
bin/regression  # every scenario in tests/scenarios, on Linux
bin/measure     # only speed, memory and mouse checks, on Linux
```

`bin/regression` and `bin/measure` open the app on a private off-screen display, so they never touch your desktop. They need `sway`, `grim`, `wtype` and Python 3.

## What is in here

- `app/` is BloodQL
- `tests/scenarios/` has every scenario the app has to pass, written down step by step
- `pkg/` is Blood's own window toolkit, fetched at the 0.0.19 release, with our fixes from `patches/`. It is built as part of this project because [Blood cannot build it on Linux as an outside package](https://github.com/anomalyco/blood/issues/229)
- [docs/PRD.md](PRD.md) describes every feature, and [docs/RULES.md](RULES.md) says how the code is written

BloodQL is under the MIT license. The IBM Plex fonts are under the SIL Open Font License, in `assets/fonts/OFL.txt`.

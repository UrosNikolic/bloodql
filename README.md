# BloodQL

A desktop database client written in [Blood](https://github.com/anomalyco/blood). This is the first speed test, one window with the real sidebar and a table of a million made-up orders held in memory. It does not connect to a database yet.

```sh
bin/setup   # once
bin/run
bin/test
bin/measure # speed and memory against the PRD's targets
```

What we are building is in [docs/PRD.md](docs/PRD.md).

`bin/measure` opens the app on a private off-screen display, so it never touches your desktop. It needs `sway`, `grim`, `wtype` and Python 3.

It runs on Linux x86_64 and needs Blood 0.0.19, clang and Rust (to build the graphics library), plus the usual desktop libraries (Wayland, XCB, xkbcommon, HarfBuzz, FreeType, Fontconfig, Vulkan).

`pkg/` is Blood's own window toolkit, fetched at the 0.0.19 release, with our fixes from `patches/`. It is built as part of this project because [Blood cannot yet build it on Linux as an outside package](https://github.com/anomalyco/blood/issues/229).

BloodQL is released under the MIT license. The IBM Plex fonts are under the SIL Open Font License, in `assets/fonts/OFL.txt`.

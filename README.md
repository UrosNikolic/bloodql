# BloodQL

A desktop database client written in [Blood](https://github.com/anomalyco/blood). This is the first speed test, one window with the real sidebar and a table of a million made-up orders held in memory. It does not connect to a database yet.

```sh
bin/setup       # once, and again after pulling
bin/run         # builds and opens the app
bin/test        # unit tests
bin/regression  # every scenario in tests/scenarios, on Linux
bin/measure     # only speed, memory and mouse checks, on Linux
```

What we are building is in [docs/PRD.md](docs/PRD.md).

Setup fetches Blood 0.0.19 into the project folder, so you do not install it yourself.

`bin/regression` and `bin/measure` open the app on a private off-screen display, so they never touch your desktop. They need `sway`, `grim`, `wtype` and Python 3.

On a Mac it needs Apple Silicon, macOS 15 or newer and Xcode's command line tools (`xcode-select --install`). `bin/run` makes `build/BloodQL.app`, which you can also double-click or drag to Applications.

On Linux x86_64 it needs clang and Rust (to build the graphics library), plus the usual desktop libraries (Wayland, XCB, xkbcommon, HarfBuzz, FreeType, Fontconfig, Vulkan).

`pkg/` is Blood's own window toolkit, fetched at the 0.0.19 release, with our fixes from `patches/`. It is built as part of this project because [Blood cannot yet build it on Linux as an outside package](https://github.com/anomalyco/blood/issues/229).

BloodQL is released under the MIT license. The IBM Plex fonts are under the SIL Open Font License, in `assets/fonts/OFL.txt`.

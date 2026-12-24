# BloodQL

The fastest open source database GUI. PostgreSQL, MySQL, SQLite and ClickHouse on macOS and Linux, free, written in [Blood](https://github.com/anomalyco/blood). It can take over the connections you have in TablePlus, DBeaver, DataGrip or pgAdmin. You can browse and edit rows, change tables, write SQL, see a diagram of the schema, bring files in and out, copy tables from one database into another, back up and restore, and let coding agents work with your databases while you allow every change.

```sh
bin/setup       # once, and again after pulling
bin/run         # builds and opens the app
bin/test        # unit tests
bin/regression  # every scenario in tests/scenarios, on Linux
bin/measure     # only speed, memory and mouse checks, on Linux
```

To connect Claude Code, open Agents in the app and copy the line it shows, or run this from the project folder.

```sh
claude mcp add --scope user bloodql -- "$PWD/build/bloodql" mcp
codex mcp add bloodql -- "$PWD/build/bloodql" mcp
```

Then ask it to add a connection. BloodQL opens the filled in form, and you type the password and save. New connections are closed to agents until you allow them under Agents.

The app can write this for you. Choose the agent under Agents and press "Add it for me". It shows the lines first, changes nothing else in that file, and can be undone.

An agent that needs an address instead of a program gets one from this.

```sh
build/bloodql mcp --http
```

It listens on this computer only, at `http://127.0.0.1:7717/mcp`, and says what to enter. The token is in `agents.token` in the config folder. Another port goes behind `--port`.

## Protecting a database

The lock beside the name of a connection has three levels. Careful asks once before rows are copied. Paranoid hides personal data until you ask for it, wants the name of the connection before anything is changed, copied or exported, and locks after five minutes. Every part can be set by itself under All protection settings. What was copied or exported is listed in Settings under Safety. Agents follow the same rules, and can only protect a database more by themselves.

## Asking the assistant

Press `Cmd J`, or `Ctrl J` on Linux. Choose a model in Settings under Assistant, from Anthropic, OpenAI, Ollama or any server that speaks like OpenAI. You bring your own key, and it stays in your keyring. Without a model it still answers where a column is and how two tables connect.

It sees the names and types of tables, and no rows unless the connection allows it. That choice, and the tables and columns it must never hear about, are in the connection under Safety. The eye above the conversation shows every request word for word. SQL it writes opens as a query and never runs by itself.

What we are building is in [docs/PRD.md](docs/PRD.md).

Setup fetches Blood 0.0.19 into the project folder, so you do not install it yourself.

`bin/regression` and `bin/measure` open the app on a private off-screen display, so they never touch your desktop. They need `sway`, `grim`, `wtype` and Python 3.

On a Mac it needs Apple Silicon, macOS 15 or newer and Xcode's command line tools (`xcode-select --install`). `bin/run` makes `build/BloodQL.app`, which you can also double-click or drag to Applications.

On Linux x86_64 it needs clang and Rust (to build the graphics library), plus the usual desktop libraries (Wayland, XCB, xkbcommon, HarfBuzz, FreeType, Fontconfig, Vulkan).

`pkg/` is Blood's own window toolkit, fetched at the 0.0.19 release, with our fixes from `patches/`. It is built as part of this project because [Blood cannot yet build it on Linux as an outside package](https://github.com/anomalyco/blood/issues/229).

BloodQL is released under the MIT license. The IBM Plex fonts are under the SIL Open Font License, in `assets/fonts/OFL.txt`.

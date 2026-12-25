# Working on BloodQL

BloodQL is a desktop database client written in [Blood](https://blood-lang.org), with its database engines in C. The plan is `docs/PRD.md`, and every feature there has a number.

## Start

    bin/setup                 fetches and builds everything it needs, once
    bin/build                 builds the app into build/bloodql
    bin/run                   builds and starts it

After a change in `app/engines/helper.py`, run `python3 tools/embed.py`.

## Test

    bin/lab up                starts Postgres 14 to 19, MySQL and ClickHouse in containers, with the same data every time
    bin/lab status            lists them with the link to each
    bin/lab break pg15 slow   breaks one server. It can be cut, slow, stop or expire-cert
    bin/lab fix pg15          undoes every break
    . bin/env && blood test app/reach.blood     runs the tests of one file
    bin/regression            runs every scenario and writes one report

The lab only ever touches containers it started and labelled itself. Tests that make tables use a database or schema of their own, whose name ends in `_test`.

Every behaviour has a scenario in `tests/scenarios`, with the steps, what is expected and what checks it. A new feature comes with its scenario, and a bug that was fixed comes with the scenario that would have caught it.

## Rules

- `patches/` holds our changes to Blood's window toolkit and to the Postgres library. `bin/setup` applies them, so a change in `pkg/` or `app/vendor/` only counts once it is a patch.
- Whatever a person can do or set in the app, an agent can do or set over MCP. See `docs/MCP.md`.
- Passwords go to the system keyring and nowhere else, and never into a log or a message.
- The app has to compile on a Mac and on Linux.

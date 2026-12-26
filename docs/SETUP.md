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

## SQL Server

Choose **SQL Server** in the connection form or paste `sqlserver://reader@db.example.com:1433/shop`. A link that starts with `mssql://` works too. Enter the password in the app. Use a SQL Server login and the TCP port of the instance. BloodQL speaks TDS 7.4 directly over TLS. It needs no ODBC driver or command line client.

Full check uses the name and certificate of the server. For a private CA, choose its certificate. To trust one exact server certificate instead, choose that certificate from a trusted source. Replace it when the server changes its certificate. The **Required** setting encrypts the connection without checking who answered.

Use a login with only SELECT permission for read access. Some table and view scripts also need `VIEW DEFINITION` permission. BloodQL omits a script if a hidden expression would make it incomplete. SQL Server has no read-only transactions. BloodQL checks statements before sending them, but the server decides what a login may do. You can put `SET LOCK_TIMEOUT 5000` in **Run after connecting** to wait at most five seconds for a lock. Windows integrated authentication and instance discovery are unavailable.

Put `GO` on a line of its own to separate batches. A query can bind up to 2,098 values. BloodQL splits large imports into groups of up to 1,000 rows.

BloodQL reads Unicode columns and treats `char`, `varchar` and `text` as UTF-8 or Windows-1252. For another code page, convert the column to `nvarchar(max)` in your query.

## Your old connections

The start page pulls over the connections you have in TablePlus, DBeaver, DataGrip, DBX or pgAdmin.

## Tests

```sh
bin/test        # unit tests
bin/regression  # every scenario in tests/scenarios, on Linux
bin/measure     # only speed, memory and mouse checks, on Linux
```

`bin/regression` and `bin/measure` open the app on a private off-screen display, so they never touch your desktop. They need `sway`, `grim`, `wtype` and Python 3.

### Test with SQL Server

`bin/test` works without SQL Server. To include the database tests, use a disposable instance on the loopback address with an empty database called `bloodql_test`. The tests sign in as `sa`, create and drop schemas, tables and a database user without a login in that database and end one of their own sessions. They use encryption without checking the certificate of the local test instance.

Set `BLOODQL_SQLSERVER_TEST_PASSWORD_FROM` to a command that reads the test password from your password manager. If the instance listens on a port other than 1433, set `BLOODQL_SQLSERVER_TEST_PORT` too. Then run

```sh
. bin/env
blood test --timeout=120 app/sqlserver_tests.blood app/sqlserver_catalog_tests.blood app/tsql_tests.blood
```

## What is in here

- `app/` is BloodQL
- `tests/scenarios/` has every scenario the app has to pass, written down step by step
- `pkg/` is Blood's own window toolkit, fetched at the 0.0.19 release, with our fixes from `patches/`. It is built as part of this project because [Blood cannot build it on Linux as an outside package](https://github.com/anomalyco/blood/issues/229)
- [docs/PRD.md](PRD.md) describes every feature, and [docs/RULES.md](RULES.md) says how the code is written

BloodQL is under the MIT license. The IBM Plex fonts are under the SIL Open Font License, in `assets/fonts/OFL.txt`.

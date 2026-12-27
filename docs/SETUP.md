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

Choose **SQL Server** in the connection form or paste `sqlserver://reader@db.example.com:1433/shop`. A link that starts with `mssql://` works too. A connection string of .NET, ODBC or Java works as it is. Enter the password in the app. An instance with a name, as in `db.example.com\SALES`, is found by itself. BloodQL speaks TDS 7.4 and 8.0 directly over TLS. It needs no ODBC driver or command line client.

It signs in with a SQL Server login, with a Windows account written as `CORP\ana`, with the Kerberos ticket of your computer when user and password are empty, or with a Microsoft Entra token that a command gives. A server that wants Extended Protection for Windows accounts is not supported.

Full check uses the name and certificate of the server. For a private CA, choose its certificate. To trust one exact server certificate instead, choose that certificate from a trusted source. Replace it when the server changes its certificate. The **Required** setting encrypts the connection without checking who answered.

Use a login with only SELECT permission for read access. Some table and view scripts also need `VIEW DEFINITION` permission. BloodQL omits a script if a hidden expression would make it incomplete. SQL Server has no read-only transactions. BloodQL checks statements before sending them, but the server decides what a login may do. You can put `SET LOCK_TIMEOUT 5000` in **Run after connecting** to wait at most five seconds for a lock.

Put `GO` on a line of its own to separate batches, and `GO 5` to run one five times. A batch with several answers shows all of them. A query can bind up to 2,098 values. Imports go in with the bulk load of SQL Server, so a million rows take about two seconds. An import into a table that somebody else has locked waits for it, and Stop ends it.

Costliest statements and Running now need `VIEW SERVER STATE`. Without it BloodQL shows the statement that grants it. Lists are read without waiting for changes that others have open, so a forgotten migration never keeps them empty.

BloodQL reads text in every collation SQL Server has, also the old ones such as Cyrillic, Greek or Japanese in `char` and `varchar`.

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

`bin/test` works without SQL Server. The lab has 2019, 2022 and 2025 in containers. Starting one accepts Microsoft's terms for the Developer edition, so `bin/lab up` alone leaves them out and you name them.

```sh
bin/lab up ms19 ms22 ms25 ms25s
bin/regression
```

`bin/regression` runs every SQL Server scenario on each of the three that is up. For one file on one version, say where it is.

```sh
. bin/env
export BLOODQL_SQLSERVER_TEST_PASSWORD_FROM='printf Lab-only-1' BLOODQL_SQLSERVER_TEST_PORT=56625
blood test --timeout=120 app/sqlserver_tests.blood
```

Any other instance works too, as long as it is disposable, on the loopback address and has an empty database called `bloodql_test`. The tests sign in as `sa` and make and drop schemas, tables, users and logins.

## What is in here

- `app/` is BloodQL
- `tests/scenarios/` has every scenario the app has to pass, written down step by step
- `pkg/` is Blood's own window toolkit, fetched at the 0.0.19 release, with our fixes from `patches/`. It is built as part of this project because [Blood cannot build it on Linux as an outside package](https://github.com/anomalyco/blood/issues/229)
- [docs/PRD.md](PRD.md) describes every feature, and [docs/RULES.md](RULES.md) says how the code is written

BloodQL is under the MIT license. The IBM Plex fonts are under the SIL Open Font License, in `assets/fonts/OFL.txt`.

## Teradata through ODBC (experimental)

Install a 64-bit unixODBC manager and a compatible Teradata driver on the machine running BloodQL. The manager is loaded on demand. The driver and manager must be visible to that process. On Linux it looks for `libodbc.so.2` and on macOS for `libodbc.2.dylib`. A Windows DSN is separate from a Linux DSN in WSL. This connector does not port the desktop app to Windows.

1. Configure a trusted DSN in the driver manager with the server, default database, UTF-8 session character set, certificate checks and logon mechanism (for example LDAP). Use a database account with read-only permissions. Keep passwords out of the DSN and links.
2. Choose **Teradata** in Add a database or paste `teradata://reader@SampleDSN`. Enter the password in BloodQL and choose **Test**. The test runs a constant SELECT.
3. Run `SELECT 42 AS answer` in the editor. Expect a single row containing 42. To check the current database on Teradata, run `SELECT DATABASE`.

The connector accepts one SELECT at a time. It rejects parameters, batches, leading comments, INTO and embedded semicolons, even inside text. CTEs starting with WITH, edits, transactions, table browsing and binary results are outside this first version. The sidebar asks for the current database only. Read-only mode in ODBC is advisory. The server must enforce permissions.

The session worker calls Blood through a native callback. Blood owns the ODBC environment and connection handles until close and releases each statement after fetching. It fetches one row at a time, passing text straight to BloodQL's result buffers for short cells. Longer cells use a temporary buffer up to 16 MiB. A NULL indicator stays distinct from an empty string. Errors show SQLSTATE so driver messages cannot reveal a password.

### Local connector test

After `bin/setup`, install unixODBC and a SQLite 3 ODBC driver. Pass the absolute driver path for your installation, for example

```sh
bin/test-odbc /usr/lib/x86_64-linux-gnu/odbc/libsqlite3odbc.so
```

The script creates a temporary DSN for an in-memory SQLite database. It exercises the driver manager and BloodQL session worker without a Teradata login. The two fixture tests only run their database checks with `BLOODQL_ODBC_TEST=1`. Test a real Teradata DSN separately before relying on driver-specific behavior.

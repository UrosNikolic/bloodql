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

## MariaDB

Paste an address such as `mariadb://ana@db.example.com/shop`, or the `jdbc:mariadb://` link you already have. To type it in, choose Add a database, then Set up by hand, then MariaDB.

1. Fill in the host, the port, the database and the user. MariaDB answers on 3306 unless somebody changed it
2. Type the password. It works the same for `mysql_native_password`, `ed25519`, `parsec`, `caching_sha2_password` and PAM, and one that would go over the line in the open waits for an encrypted one
3. Under Encryption, choose how strict to be. A server on this computer starts without it, and any other with the full check

BloodQL is tested with MariaDB 10.6, 10.11, 11.4, 11.8 and 13.1. Backups need `mariadb-dump`, which comes with the MariaDB client.

- macOS with Homebrew `brew install mariadb`
- Debian and Ubuntu `sudo apt install mariadb-client`
- Fedora `sudo dnf install mariadb`
- Arch `sudo pacman -S mariadb-clients`

The [MariaDB page of the help](help/12-mariadb.md) shows the rest, from the rows of last week to fixing a slow query.

## DuckDB

Paste the path of the file, or run `bloodql shop.duckdb`. To type it in, choose Add a database, then Set up by hand, then DuckDB.

The first time, press Get the engine. It is DuckDB's own library, 28 MB, straight from DuckDB's release page, and BloodQL checks that it is the very one it was tested with. It stays on this computer and nothing else has to be installed. `bloodql get duckdb` does the same without the window.

The [DuckDB page of the help](help/12-duckdb.md) shows the rest, from editing lists to asking a CSV file.

## Convex

Open your project in the Convex dashboard, go to the settings of the deployment, and copy two things. The Cloud URL, such as `https://happy-otter-123.eu-west-1.convex.cloud`, and a deploy key.

1. Choose Add a database, then Set up by hand, then Convex
2. Paste the Cloud URL and the key

A production key marks the connection as production by itself. A key that can only read makes the whole connection read only. For a server of your own, take its address and its admin key.

You can also choose From another app and type the folder of your project. BloodQL reads the deployment from its `.env.local`.

The [Convex page of the help](help/12-convex.md) shows the rest, from filters on an index to calling a function as one of your users.

## Trino

Paste an address such as `trino://ana@trino.example.com:8443/lake/sales`, or the `jdbc:trino://` link you already have. To type it in, choose Add a database, then Set up by hand, then Trino.

1. Fill in the host and the port. Without a certificate Trino answers on 8080, and with one usually on 8443 or 443
2. Write the catalog and the schema with a slash between them, such as `lake/sales`
3. Choose how you sign in

**Password** and **Token** are kept in your keyring, or come from a command. **Browser** is for a company with its own sign-in, such as Okta or Entra. Its page opens once for all tabs, and the sign-in is kept in your keyring until it runs out. A client certificate goes under Encryption. Trino takes any of them only over an encrypted connection.

BloodQL is tested with Trino 484 and needs 431 or newer.

The [Trino page of the help](help/12-trino.md) shows the rest, from joining two catalogs to cleaning up the files of a lake.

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

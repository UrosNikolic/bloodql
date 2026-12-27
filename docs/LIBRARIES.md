# The libraries inside BloodQL

They are built from source by `bin/setup`, with their version and checksum written down there, and become part of the app. Nobody has to install them.

| Library | What it does | Licence |
| --- | --- | --- |
| libpq 18, the official Postgres client | Talks to Postgres | PostgreSQL |
| OpenSSL 3.5 | Encrypts connections to Postgres, MySQL, SQL Server and ClickHouse, and checks certificates | Apache 2.0 |
| SQLite | Reads and writes SQLite files | Public domain |
| wgpu-native, on Linux | Draws the window | MIT or Apache 2.0 |

## Why OpenSSL

A database client holds the keys to everything, so its encryption has to be something many people have looked at. Blood's own encryption has had no audit, and does not speak TLS 1.2 or send client certificates, which many servers still ask for. OpenSSL is audited, speaks TLS 1.2 and 1.3, takes client certificates, and is what the official Postgres client is made for. Its long-term version gets security fixes for years.

What each check refuses, and what it says, is tested against real servers with expired, self-signed, wrong and unknown certificates. The scenarios are TRUST-01 to TRUST-04.

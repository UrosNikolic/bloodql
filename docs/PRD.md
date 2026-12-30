# BloodQL 1.0

## What this is

BloodQL is a desktop database client for PostgreSQL, MySQL, MariaDB, SQL Server, SQLite, DuckDB, ClickHouse, Cloudflare D1, Convex and Trino, written in Blood. It opens in one bounce, stays small in memory, and covers the whole job. You connect, look at rows, change them, change the tables, draw the schema, write and schedule queries, and turn them into dashboards and reports. A coding agent can do the same work through MCP, with you approving what matters.

BloodQL is open source under the MIT licence.

This document describes version 1.0. Everything numbered here is in 1.0. The build order near the end says what gets built first, not what gets left out.

The screens on the App page of this canvas are the design. Where the text and a screen disagree, the text wins and the screen gets fixed.

### Principles

- **Nothing changes without a look.** Every edit to a row or a table waits in one review window that shows the exact SQL.
- **Careful where it counts.** Each connection can be as open or as paranoid as its data needs.
- **Fast is a feature.** A slow frame or a slow start is a bug with the same weight as a wrong result.
- **One obvious way.** Each action has one place in the interface, one shortcut, and one MCP tool.
- **Your files, plain text.** Queries, boards, saved views and settings are readable files that work with git.
- **Honest numbers.** An estimate is marked as an estimate. A cut-off result says it is cut off.

## Who it is for

| Person | What they need | What they use today |
| --- | --- | --- |
| Application developer | Check a row, fix a row, see how tables join, write a query | TablePlus, DBeaver, psql |
| Data or operations person | Saved queries, scheduled reports, dashboards | Metabase, spreadsheets |
| Developer working with coding agents | Give an agent safe database access and see what it does | Loose connection strings in config files |
| Terminal user | Vim keys, no mouse, low memory | psql, pgcli, lazysql |
| Database owner | Indexes, locks, sizes, slow queries, roles | pgAdmin, clickhouse-client |

## What success looks like

| Measure | Target for 1.0 |
| --- | --- |
| First row on screen after pasting a connection link | Under 30 seconds, including the password |
| Find any table, column or saved query | Two seconds from the search shortcut |
| Edit one value and save it | Four actions or fewer |
| Wrong write caused by the app | Zero known cases, and every report blocks the next release |
| Sessions that end in a crash | Under 1 in 1,000 |
| People who still use it after four weeks | Measured by voluntary survey only, since the app sends no usage data |

## Platforms

| ID | Requirement |
| --- | --- |
| P1 | macOS 15 and later on Apple Silicon. Blood has no Intel Mac target today, so Intel is not promised. |
| P2 | Linux on x86-64 and arm64 with glibc 2.27 or later and a Vulkan driver, on Wayland and X11. |
| P3 | The same features on both. If Blood lacks something on one system, we write the missing piece. The full list is in How it is built. |
| P4 | Follows each system. Cmd on macOS and Ctrl on Linux, native window controls, native file dialogs, native notifications, system light and dark. |
| P5 | Several windows. A table, query, diagram or board can be dragged out into its own window, and windows return after a restart. |
| P6 | A command line tool, `bloodql`, ships with the app. It opens links and files, runs saved queries, runs a schedule and starts the MCP server. |
| P7 | Works offline. Only the databases you connect to, the assistant you choose and the update check use the network. |

## Speed and memory

These are targets, not measurements. Nothing has been built yet. In Anomaly's own launch video the OpenCode terminal app, rebuilt in Blood, opens in 10 ms and uses 5 MB. That is a terminal app without a window, so ours will need more. The first milestone sets up the measuring, and a build that misses a target does not ship.

| ID | What | Target | Measured on |
| --- | --- | --- | --- |
| S1 | Click to a usable window, app not in memory | 300 ms, never more than one Dock bounce | M1 Air, and a 2020 Linux laptop |
| S2 | Click to a usable window, opened recently | 100 ms, every time and not on average | Same |
| S3 | Memory when idle with one connection open | 60 MB or less, graphics memory included | Same |
| S4 | Memory with a 1 million row result open | 150 MB or less | Same |
| S5 | Scrolling and dragging | Every frame within 8.3 ms at 120 Hz | 1 million rows, 200 columns |
| S6 | Key press to character on screen | 16 ms or less | 10,000 line query file |
| S7 | Schema diagram with 500 tables | 120 frames a second while panning and zooming | Generated schema |
| S8 | First rows of a table | Server time plus 30 ms | Local PostgreSQL |
| S9 | Processor use when idle | 0%, with no timers that redraw | Same |
| S10 | Download size | 25 MB or less | Release build |

### How the targets are met

- The window appears first, from saved layout. Connections, schema and the last tab load after it, each in its own place, without a splash screen or a full-window spinner.
- Rows stream in pages. The app keeps the pages near the screen and drops the rest, writing large results to a temporary file on disk that is deleted on close.
- Only visible rows, columns and tables are drawn.
- The schema is cached on disk per connection, shown at once, and refreshed in the background.
- The graphics library reserves about 190 MB by default. We build it with its low-memory setting, which starts at about 12 MB.
- Fonts are packed as subsets, and code for closed features is not loaded.

## Connections

| ID | Requirement | Done when |
| --- | --- | --- |
| C1 | Connect to PostgreSQL 9.4 and later, MySQL 8.0 and later, MariaDB 10.6 and later, SQL Server 2019 and later, SQLite 3 files, DuckDB files from 1.1 on, ClickHouse 24.8 and later, Cloudflare D1, Convex in its cloud or on a server of your own, and Trino 484. | The regression run passes against every supported major version. |
| C1a | Connect to Cloudflare D1 with an account, a database and an API token. | The CF scenarios pass, and `tools/d1.py` finds no difference between the pretend server and the real one. |
| C1b | Connect to SQL Server 2019 and later with a login, a Windows account, a Kerberos ticket or a Microsoft Entra token. | The MSSQL scenarios pass on 2019, 2022 and 2025, and on one that only takes strict encryption. |
| C2 | Paste a link or a file path. The app reads engine, host, port, database, user and options from it. | `postgres://`, `mysql://`, `mariadb://`, `clickhouse://`, `sqlite:` and plain paths all work, and a bad link says which part is wrong. |
| C3 | A full form with Server, SSH, Certificates and Network. | Every field in a link can also be set by hand. |
| C4 | Test shows each step, which are network, SSH, encryption, sign in and server version. | A failure names the step, the cause and one thing to try. |
| C5 | Connections have a name, a label such as Production, a colour and a folder. | The label is visible on every tab and in every save window. |
| C6 | Each connection has a safety level, described in the next section. | Read only is enforced in the database session, not only in the interface. |
| C7 | Reconnects by itself after sleep or a network change and keeps unsaved edits. | Closing a laptop for an hour loses nothing. |
| C8 | Import connections from TablePlus, DBeaver, DataGrip, DBX, pgAdmin, `pg_service.conf`, `.pgpass` and `.env` files. | A preview lists what will be imported. Passwords come along where they are plain text, and from an encrypted DBX export with its passphrase. |
| C9 | Export and share a connection without its secrets. | The exported file contains no password, key or token. |
| C10 | Limits per connection for statement time, idle time, rows fetched and number of open sessions. | Defaults are safe for production. |
| C11 | Start-up SQL per connection, plus role, search path and time zone. | Runs after every reconnect. |
| C26 | A link such as `bloodql://open?connection=Shop&table=orders` opens the app at a connection, a table and a filter. | A link from a stranger never runs a statement, and it says what it wants to open first. |
| C27 | Open and edit a SQLite file on another computer over SSH. | The file is never damaged when the line breaks, and another program that has it open is respected. |

### SSH and private networks

| ID | Requirement |
| --- | --- |
| C12 | Tunnels run through the system OpenSSH, so `~/.ssh/config`, jump hosts, agents, hardware keys and SSH certificates already work. |
| C13 | Sign in with an SSH agent, a key file with or without a passphrase, a password, or a one-time code asked for in the app. |
| C14 | One or more jump hosts, and a connection to a Unix socket on the far side. |
| C15 | Unknown host keys are shown for approval. A changed host key stops the connection, with no quick way around it. |
| C16 | SOCKS5 and HTTP proxies, with sign in. |
| C17 | A proxy command per connection, which covers Cloudflare Access, AWS Session Manager, Google Cloud SQL, Teleport and similar tools. The app starts it, watches it and stops it. |
| C18 | Private networks such as Tailscale and WireGuard work as ordinary hosts, with IPv4 and IPv6. |
| C19 | One tunnel is shared by all tabs of a connection and closes when the last one closes. |

### Encryption and secrets

| ID | Requirement |
| --- | --- |
| C20 | Four levels, which are Off, Required, Check certificate and Full check. New remote connections start on Full check. |
| C21 | TLS 1.2 and 1.3, a custom certificate authority, client certificate and key, encrypted keys, and a server name override. |
| C22 | Certificate details and expiry are shown in the test. The app warns 14 days before a client certificate expires. |
| C23 | Passwords, passphrases and tokens go to macOS Keychain or the Secret Service on Linux. Without a keyring the app asks each time. |
| C24 | A password can come from a command, which covers 1Password, Bitwarden, Vault, AWS IAM and similar short-lived credentials. It runs again when the password expires. |
| C25 | PostgreSQL sign in with SCRAM, MD5, client certificate, GSSAPI and `.pgpass`. MySQL with `caching_sha2_password`, `mysql_native_password` and client certificate. MariaDB with these, `ed25519`, `parsec` and PAM. ClickHouse with password, client certificate, SSH key and access token. |

## Safety levels

Looking at a local test file and looking at live customer data are different jobs. Each connection has a level, shown as a lock beside its name.

| Setting | Open | Careful | Paranoid |
| --- | --- | --- | --- |
| Edits | Review, then save | Review, then save | Review, then type the connection name |
| Personal data | Shown | Shown | Hidden until you ask for it |
| Export and copy | Allowed | One confirmation | Type the connection name |
| Lock when idle | Never | Never | After 5 minutes |
| Agents | Ask to write | Ask to write | Read only |
| ID | Requirement | Done when |
| K1 | Three ready levels, and every setting in the table can also be set by itself, including Never for edits and exports. A mix shows as Custom. | Changing one setting never changes another. |
| K2 | New remote connections labelled Production start as Careful. The starting level can be changed in Settings. | An imported connection follows the same rule. |
| K3 | With edits set to Never, nothing can be typed into a cell or a structure field, and the database session is read only. | A write sent straight through the MCP server is refused by the database itself. |
| K4 | Personal data is found by column name, and by looking at every value as it arrives, on this computer. Emails, phone numbers, cards and account numbers are found in any text. You can add or remove columns. | Hidden values never reach the screen, the clipboard, an export, the assistant or an agent. A filter cannot be used to guess them. |
| K5 | Showing hidden data, exporting, and copying more than one cell each count as an export, and are written to a local log with the time and the query. | The log can be opened and exported, and is kept for as long as you choose. |
| K6 | The confirmation names the environment, the number of rows and the tables. It cannot be passed by pressing Enter twice. | Tested with a held Enter key. |
| K7 | Every part can be turned off for your own machine. Turning protection down on Production asks once. | One place to do it, on the lock. |
| K8 | An agent can raise a level by itself. Lowering one always waits for you. | Tested for every setting and every order of changes. |

Hiding works on what a statement asks for, before it is sent. A statement that would tell something about a hidden column is refused with a way to show it, and never quietly changed. Two things are not caught. A function of your own that returns a hidden column under another name, and personal data inside JSON or binary values that looks like nothing in particular. Add those columns by name.

A locked window opens with the password of your account on this computer. Where the system offers no way to check it, the name of the connection is asked for.

## Rows

| ID | Requirement | Done when |
| --- | --- | --- |
| D1 | Every field can be edited in the grid, including keys, nulls, dates, numbers, booleans, enums, arrays, JSON, UUIDs and binary. | Double click, Enter or typing starts an edit. Escape cancels it. |
| D2 | Each type has a fitting editor. Enums and foreign keys get a searchable list, JSON gets a tree and a text view, dates get a calendar that also accepts typing, and binary gets a hex view and file save. | A value that the column cannot hold is refused at once, with the reason. |
| D3 | Null, empty text and default are three different things and look different. | Each has its own shortcut. |
| D4 | Edits wait in the tab, marked in the cell, until you review and save. | Edits survive a filter, a page change and a restart. |
| D5 | The review window lists every change with old and new value, the exact SQL, and undo per change. | On PostgreSQL, MySQL, SQL Server and SQLite, all row changes save in one transaction or none do. |
| D6 | If someone else changed the row in the meantime, the save stops and shows both versions. | Tested with two sessions on the same row. |
| D7 | Add, duplicate and delete rows. Paste rows from a spreadsheet. Fill down. Set one value for all selected rows. | A paste shows how columns map before anything is staged. |
| D8 | Pagination with first, previous, next, last, page number and page size, plus continuous scrolling as a setting. | Going to the next page is as fast on page 10,000 as on page 1 when the sort has an index. |
| D9 | Row counts say estimate when they are one. An exact count is one click and can be cancelled. | Opening a table with 1 billion rows never counts them. |
| D10 | Filter by typing, with columns, comparisons and values suggested, by column rules with and/or groups, or with a raw where clause. Filters can be saved. | The SQL behind a filter can be copied or opened as a query. |
| D11 | Sort by several columns. Resize, reorder, hide and freeze columns. The layout is remembered per table. | Works with 500 columns. |
| D12 | Follow a foreign key in one click, and see the rows that point back at this one. | A back button returns to the exact row. |
| D13 | A side panel shows the selected row as a form. | Every field that is editable in the grid is editable there. |
| D14 | Select cells, rows and columns. Copy as text, CSV, TSV, JSON, Markdown, SQL insert or an `in` list. | Pastes cleanly into a spreadsheet, and a copied insert gives the same rows in another table. |
| D14a | Copy the selected rows as `update` statements, with the primary key in the `where`. | The copied text gives the same rows in another copy of the table. |
| D15 | A summary of the selected cells with count, sum, average, smallest and largest. | Updates as the selection changes. |
| D16 | Tables without a primary key can be edited when a row can still be identified. Otherwise the app says why not. | An edit can never match more than one row by accident. |
| D17 | A connection can have rules that read columns, chosen by name or type, through any SQL, with named values of one's own. Secret values go to the keyring. Decrypting is one use. There are no rules until somebody writes one. | Works on every engine. A column that no rule can read shows as stored, with the reason. Agents get what is stored. |
| D18 | Find a value in every table, or in the ones that were chosen. It reads one table after another, can be paused, and lists every hit with its table and column. | A hit opens the table at that row. Nothing is written, and it says beforehand how much it will read. |
| D19 | Several tables stay open in tabs. A table opens in a new tab with `Ctrl` click, the mouse wheel, its menu or a key, and a plain click stays in the same tab. | Each tab keeps its filter, order, place and unsaved edits. Tabs can be moved, dragged out into a window, closed and brought back, and return after a restart. |

### What saving means on ClickHouse

ClickHouse is built for adding data, not changing it, and has no ordinary transactions. The app says so instead of hiding it.

- A changed value becomes a lightweight update where the table supports it. That needs two settings made when the table was created. Otherwise it becomes a mutation, which rewrites parts of the table in the background.
- The review window states which of the two will run and how much data it touches.
- Columns in the sorting or partition key cannot be updated. The app offers to insert a new row and delete the old one, and shows both statements.
- Changes run one after another. If one fails, the app stops and lists what was applied and what was not.
- Running mutations show progress and can be stopped.

### What saving means on MySQL

- Row changes on InnoDB tables save in one transaction. Tables on an engine without transactions are marked, and the review window says so.
- Table changes are different. MySQL commits after each one, so they cannot be undone as a group. The app runs them one at a time, stops at the first failure, and lists what was applied.
- Row changes always run before table changes, so a failed table change cannot take them with it.
- Before a table change, the app says whether MySQL can do it instantly, in place, or only by copying the table.

## Table structure

Every table has a Structure view next to Rows. Names, types, defaults and notes are edited in place. Changes go to the same review window as row edits, with the exact SQL.

| Area | PostgreSQL | MySQL | SQLite | ClickHouse |
| --- | --- | --- | --- | --- |
| Columns | Type, required, default, identity, generated, collation, storage, statistics, note | Type, required, default, auto increment, generated, character set, invisible, note | Type, required, default, generated, collation | Type, default kind, codec, TTL, size on disk, compression, note |
| Keys | Primary, foreign, unique, exclusion | Primary, foreign, unique | Primary, foreign, unique, rowid | Primary, sorting, partition, sampling |
| Indexes | All types, expression, partial, included columns, size, scans | B-tree, full text, spatial, expression, prefix, invisible, size, use | Expression and partial | Skipping indexes, projections |
| Rules | Checks, triggers, rules, row security | Checks, triggers | Checks, triggers | Constraints, table TTL |
| Storage | Size, bloat, dead rows, vacuum and analyze times, tablespace, partitions | Engine, row format, size, free space, partitions, next id | Pages, page size, journal mode | Engine, parts, partitions, disks, replicas, mutations |
| Access | Owner and grants per role and column | Grants per user, role and column | File permissions | Grants, roles, row policies, quotas |
| Definition | Full create script | Full create script | Full create script | Full create script |
| ID | Requirement | Done when |
| T1 | Show and edit everything in the table above that the engine allows to change. | A test compares the view with the server catalog for a reference schema on each version. |
| T2 | Rename databases, schemas, tables, columns, indexes, constraints, views, functions, sequences and enum values where the engine allows it. | Views, functions, saved queries and boards that use the old name are listed before saving. |
| T3 | Create, copy, empty and drop tables. Add, change and drop columns, indexes, keys, checks and triggers. | Every form shows its SQL as you type. |
| T4 | Say what a change costs. The review window says which lock is taken, whether the table is rewritten, and offers a safer way when there is one. | Adding an index on PostgreSQL offers the concurrent form, which runs outside the transaction and is labelled that way. |
| T5 | SQLite changes that `alter table` cannot make are done by rebuilding the table, in SQLite's documented order. | Foreign keys, indexes and triggers are checked after the rebuild. |
| T6 | Dropping or emptying a table on Production asks you to type its name. | No setting turns this off for Production. |
| T7 | Browse views, materialized views, functions, procedures, sequences, enums, domains, extensions, foreign tables, publications, dictionaries and Kafka tables, each with its definition. | Views, functions and materialized views are editable. |
| T8 | Point out unused indexes, duplicate indexes, foreign keys without an index, and tables that need a vacuum. | Each note shows the numbers it is based on and since when they were counted. |
| T9 | Compare two schemas, such as Staging and Production, and produce the SQL that makes one match the other. | Applying the script to a copy leaves no differences. |

## Schema diagram

The diagram is a working view of the schema, not a picture of it. It opens already arranged, and everything can be moved.

| ID | Requirement | Done when |
| --- | --- | --- |
| E1 | Shows tables, columns, types, keys and links, with line ends that say one, many and optional. | Matches the server catalog exactly. |
| E2 | Pan by dragging, scrolling or the keyboard. Zoom with pinch, wheel or buttons, staying centred on the pointer. | Meets S7 with 500 tables. |
| E3 | Detail changes with zoom. Far away shows names, closer shows keys, closer still shows every column. | Text is readable or absent, never a blur. |
| E4 | Drag one table or many. Lines find a new way around tables while you drag. | Positions are saved and synced through the project file. |
| E5 | Pick a subset from the table list, by selecting an area, by search, or by taking a table and what it links to, one or more steps out. | A subset can be saved as a named view. |
| E6 | Arrange automatically by links, by schema or by size. Selected tables can be aligned and spaced. | The same input always gives the same layout. Tables that were pinned stay put. |
| E7 | Click a table for its size, row count, note, links in both directions, indexes, checks and triggers. | Opening its rows or structure is one click from there. |
| E8 | Click a line for the two columns, whether it is required, and what happens on delete and update. | Both ends can be opened. |
| E9 | Pick two or more tables to see the shortest path between them, with the join written out. | The join opens as a query and runs. |
| E10 | Find a table or column and light up every match. | Works on 10,000 columns without a delay you can feel. |
| E11 | Guess links where there are no foreign keys, from names and types. Guesses are dashed and can be confirmed or dismissed. | ClickHouse schemas are usable from the start. |
| E12 | Edit from the diagram. Drag from column to column to add a foreign key, add a table, add a column, rename in place. | Changes go to the review window like any other. |
| E13 | Groups, colours and notes for parts of a large schema. | Saved with the view. |
| E14 | A small map in the corner that can be dragged. | Hidden when everything already fits. |
| E15 | Colour tables by size, by activity or by unused indexes. | A legend shows the scale. |
| E16 | Compare with another connection or an earlier date, with added, removed and changed tables marked. | Uses the same engine as T9. |
| E17 | Export as SVG, PNG, PDF, Mermaid, DBML and SQL. Import DBML and SQL to plan a schema before it exists. | An exported file opens in other tools without repair. |
| E18 | Full use from the keyboard, and a table list that a screen reader can follow. | A person who cannot see the diagram can still trace every link. |

## Queries

| ID | Requirement | Done when |
| --- | --- | --- |
| Q1 | An editor with highlighting for each engine's own SQL, line numbers, folding, bracket matching, several cursors, find and replace, and comment toggle. | Meets S6 on a 10,000 line file. |
| Q2 | Completion for tables, columns, functions, aliases and joins. A join suggests its condition from foreign keys. | Suggestions show within 30 ms and never block typing. |
| Q3 | Run the statement under the cursor, the selection, or everything. The statement that will run is marked before you run it. | Semicolons inside strings, functions and comments never split a statement. |
| Q4 | Run all gives one result tab for each statement, with its own time and row count. Stop or continue on error is a choice. | The failing statement is marked in the text, at the position the server reports. |
| Q5 | Cancel stops the query on the server, not only in the window. | Checked in the server's activity list. |
| Q6 | Several queries run at the same time in different tabs, each on its own session. | A slow query never blocks another tab. |
| Q7 | Transactions can be automatic or manual, with commit and roll back always in view when one is open. | Closing a tab with an open transaction asks first. |
| Q8 | Results behave like the row grid, and can be edited when each row traces back to one table. | The app says why when a result cannot be edited. |
| Q9 | Results show as a table, a chart or text. Pin a result to compare it with the next run. | A comparison marks added, removed and changed rows. |
| Q10 | Parameters such as `:country` become fields above the result, with types, defaults and lists. | Values are sent as parameters, never pasted into the text. |
| Q11 | A plan view for `explain` as a tree with time, rows, estimates and the slowest step marked. Above it stands, in plain words, what makes the statement slow, why, and what helps, with the biggest saving first. A fix is ready to run, such as an index, new statistics or another way to write the statement. Every step says what it does when somebody asks. | PostgreSQL, MySQL, SQLite and ClickHouse each show their own plan. Every finding is checked against a real server on which the fix is applied and the time measured again. Nothing is claimed about a plan that was not measured. |
| Q11a | Two plans of one statement side by side, before and after a change, with what became faster and slower. | A plan can be kept, and the next one is compared with it. |
| Q12 | Format SQL in the style you choose. Check SQL while typing for unknown names and risky statements. | Formatting never changes what a query does. |
| Q13 | An `update` or `delete` without a `where` asks first, and shows how many rows it would touch. | Applies to people and agents alike. |
| Q28 | What the server says while a statement runs, such as `raise notice` and warnings, stands beside the answer as it arrives. | Tested on PostgreSQL, MySQL and ClickHouse with a statement that talks for ten seconds. |

### Saving, grouping and snippets

| ID | Requirement |
| --- | --- |
| Q14 | Queries are saved as `.sql` files. The file name and its folder are the name, and the note, tags and connection are comments at the top, such as `-- note: Paid orders`. Folders nest, and queries move by dragging. |
| Q15 | A new query is kept as a draft from the first character. Nothing is lost on a crash. |
| Q16 | Open, rename, duplicate, copy, export and delete, with deleted queries kept for 30 days. |
| Q17 | A query belongs to one connection, one engine or a project, and can be run against another connection from a menu. |
| Q18 | Snippets are inserted at the cursor from the list, by search or by a short word and Tab. They can have fields to fill in, written as `${1:table}`, `$1` for the same words again and `$0` for the end. A saved query in the folder `Snippets` is a snippet, and its name is the short word. |
| Q19 | History keeps every statement that ran, with time, connection, duration, rows and who ran it, which is you, a schedule or an agent. It is searchable and stays on this computer. |
| Q20 | Earlier versions of a saved query can be compared and restored. One is kept for every ten minutes in which it changed, up to 50. |

### Schedules

| ID | Requirement | Done when |
| --- | --- | --- |
| Q21 | Run any saved query or board every hour, day, weekday, week or month, or by a cron line, in a chosen time zone. | The next three run times are shown before saving. |
| Q22 | Always report, only when rows come back, or only when the result changed. | Tested for each case, including an empty result. |
| Q23 | Keep the result, save a CSV, Parquet, JSON or PDF file, send an email, call a webhook, or show a notification. | Each has a Send test button. |
| Q24 | Runs even when no window is open, using the system scheduler, which is launchd on macOS and systemd on Linux. | No BloodQL process stays in memory between runs. |
| Q25 | Runs missed while the computer slept run once when it wakes, if you want that. | The history says the run was late. |
| Q26 | A failure retries, then notifies you with the error. | A schedule never fails silently. |
| Q27 | Scheduled runs are read only unless writing is turned on for that schedule. | Enforced in the database session. |
| Q29 | Back up a database on a schedule and keep the last few. | An old backup is only deleted after a new one was made and checked. |

A schedule runs on your computer, so a computer that is off cannot run it. The same `bloodql run` command works on a server for jobs that must never be late.

## Vim mode

Vim mode is part of the editor, not an add-on. It is off by default and can be turned on in one click. It also works in the board editor.

| Group | Included |
| --- | --- |
| Modes | Normal, insert, replace, visual, visual line, visual block, command line |
| Motions | `h j k l`, `w b e ge` and capitals, `0 ^ $`, `gg G`, `f F t T ; ,`, `%`, `{ }`, `( )`, `H M L`, `* #`, `/ ? n N`, `Ctrl d u f b` |
| Changes | `d c y` with any motion or object, `x X r R s S D C Y`, `J`, `gu gU g~`, `> < =`, `p P`, `Ctrl a x`, `.` |
| Objects | `iw aw iW aW`, quotes, brackets, `ip ap`, and `is as` for a SQL statement |
| Counts and registers | Counts everywhere, named registers, system clipboard with `"+`, macros with `q` and `@` |
| Marks and jumps | `m`, backtick, quote, `Ctrl o`, `Ctrl i` |
| Undo | `u` and `Ctrl r`, with an insert counted as one step |
| Command line | `:w`, `:q`, `:wq`, `:s` with ranges and flags, `:g`, `:noh`, `:set`, `:run`, `:runall`, and line numbers |
| Extras | Surround, comment toggle, `gd` to a table's structure, `K` for details, `]d` and `[d` to the next mistake and the one before |
| ID | Requirement | Done when |
| V1 | The mode, pending keys and position are always visible in the editor. Each mode has its own cursor shape. | A person can tell the mode without typing. |
| V2 | Selections are highlighted exactly, including blocks and line ends. | Compared with Neovim on a shared set of cases. |
| V3 | The same keys move through the grid. `h j k l` moves between cells, `i` edits, `v` selects, `y` copies, `/` filters. | The mouse is never needed in Rows. |
| V4 | Your own key maps, per mode, with a leader key and any app command as the target. Edited in Settings or in a file. | `jk` for Escape and `Space r` for Run both work. A line that is not understood is pointed out while you type. |
| V6 | Cursor shapes, relative line numbers, clipboard sharing, timeout and which app shortcuts win are all settings. | A Vim user can reproduce the basics of their own setup. |
| V5 | App shortcuts keep working in every mode. | Conflicts are listed in Settings. |

## Assistant

The assistant sits in a panel on the right of every screen and knows the schema of the open connection.

| ID | Requirement | Done when |
| --- | --- | --- |
| A1 | Answers questions about the schema, such as how two tables connect, where a column is, what is biggest and what is unused. | Every table and column it names is checked against the schema, and links to it. |
| A2 | Lights up its answer in the diagram. | One click from the answer. |
| A3 | Writes, explains, fixes and speeds up queries. New SQL opens as a query and never runs by itself. | The SQL is checked against the server before it is shown. |
| A4 | Explains an error from the place where it appeared. | The failing statement and the message are sent along. |
| A5 | Builds a board or a tile from a sentence. | The result is ordinary board code that you can edit. |
| A6 | Works with Anthropic, OpenAI, Gemini, any compatible address, or a local model through Ollama. You bring your own key. | Without a key, schema questions such as paths and search still work, since those are calculated and not generated. |
| A7 | Sends names, types and notes only. Sending rows is off, and can be set to ask first or always per connection. | A log shows exactly what was sent. |
| A8 | Tables and columns can be hidden from it. | Hidden names never leave the computer. |
| A9 | Conversations are kept per connection on this computer and can be deleted. | Deleting removes the file. |
| A10 | Text found in the database is treated as data, never as instructions. | Tested with rows that contain instructions. |

A server is asked straight from this computer, over HTTPS. Plain HTTP works on this computer and on addresses of your own network. Every query it shows was planned by the database first, and one that is refused goes back to the model before anybody sees it. A statement that cannot be planned is shown with that said. Rows are read in a session that takes no changes. Messages of the server lose the values they repeat, unless the person wrote them.

The check for hidden names knows tables and columns. A view or a function that reads a hidden table under another name is not recognised, so it has to be hidden as well.

## Agents and MCP

BloodQL is an MCP server. Claude Code, Codex, Cursor, VS Code, OpenCode and other agents can use your connections without ever holding a password.

| ID | Requirement | Done when |
| --- | --- | --- |
| M1 | Setup is one line for each agent, shown in the app with a copy button. The app can also write the config file after showing the change. | Works from a clean install in under a minute. Only the entry of BloodQL changes in that file, and it can be undone. |
| M2 | Runs over standard input and output through `bloodql mcp`, or over local HTTP with a token. | HTTP listens on this computer only, refuses other hosts, other origins and a wrong token, and gives every agent a process of its own. |
| M3 | An agent can be told to set up a connection. It fills in host, SSH, certificates and network. You review it, type the password and save. | The agent never receives a password, key or token, in answers, errors or logs. A change that leads a saved connection to another server leaves the saved password out until a person types it again. |
| M4 | Access per connection, which is Off, Read only or Ask to write. It is not per agent, since an agent says its own name and could say another one. New connections start as Off. | Read only is enforced in the database session. |
| M5 | A write shows its SQL, the number of rows and what it does. You allow it once or deny it. | The statement that runs is byte for byte the one that was approved. |
| M6 | A log lists every call by agent, time, connection, statement and result. | It can be searched and exported. |
| M9 | Every setting in the app can be read and changed by an agent, including themes, key maps, shortcuts and safety levels. You choose Never, Ask or Yes. | Changes appear at once in the open app, are written to the log, and can be undone. Lowering safety always asks, even on Yes. |
| M7 | Limits on rows, time and size per call. | An agent cannot fill its context, or your disk, by accident. |
| M8 | Everything the app can do has a tool, using the same code and the same checks. A feature is not finished until an agent can do it and configure it. | A test compares the tool list with the command list, and the settings an agent sees with the settings in the app. |

### Tools

| Tool | What it does | Needs |
| --- | --- | --- |
| `list_connections`, `get_connection` | Names, engine, label and access level | Nothing |
| `find_connections` | Connections that other apps have saved, without passwords | Nothing |
| `export_connection` | A file that somebody else can import, without password, key or token | Nothing |
| `add_connection`, `update_connection`, `test_connection` | Prepares a connection for your review | Your approval |
| `protect_connection` | Changes the level or single settings of a connection | Your approval, only to protect it less |
| `list_tables`, `describe_table`, `search_schema` | Columns, indexes, links, sizes, notes | Read |
| `find_value` | Which columns of which tables have a value | Read |
| `mark_diagram` | Puts tables into a named group, or a note on a table, in BloodQL's own files | Read |
| `settle_link` | Keeps or removes a link that BloodQL guessed, in its own notes | Read |
| `make_link` | A link that opens the app at a table, for a note or a chat | Read |
| `find_path`, `get_diagram` | The joins between tables, and a diagram as Mermaid, DBML, SVG, PNG or PDF | Read |
| `plan_schema` | A schema from DBML or SQL that does not exist yet, as SQL for any of the four databases or as a diagram | Nothing |
| `run_query`, `explain_query` | Rows in pages, or the plan | Read |
| `propose_change` | A row or table change with its SQL and row count | Your approval |
| `list_queries`, `save_query`, `run_saved_query` | Saved queries and snippets | Read |
| `list_boards`, `save_board`, `render_board` | Board code, and a picture of the result | Read |
| `create_schedule`, `remove_schedule`, `list_schedules`, `get_run` | Schedules, alerts and their history. Saving a query or board that runs on a schedule asks too. | Your approval to create, change or remove |
| `get_settings`, `change_setting`, `list_themes`, `save_theme` | Every setting, theme and key map | Your choice in Settings |
| `costly_queries`, `get_activity` | The costliest statements with advice, and what runs now with who waits for whom | Read |

## Dashboards and reports

A board is a short text file. The code and the board sit side by side, and each change shows as you type.

~ board "Daily sales" {

~   refresh 5m

~   filter range last 30 days

~ }

~

~ line "Revenue" {

~   width 12

~   format usd

~   compare previous

~   sql select day, sum(total) from orders group by day

~ }

| ID | Requirement | Done when |
| --- | --- | --- |
| B1 | Tiles for number, line, area, bar, stacked bar, table, pie, scatter, heat map, funnel, retention and text. | Each has sensible defaults from the query's columns. |
| B2 | Build in code or with the mouse. Dragging and resizing a tile rewrites the code. | A round trip keeps comments and spacing. |
| B3 | Filters for the whole board, such as dates, country or any list from a query. | Values are sent as parameters. |
| B4 | Compare with the period before, set a target, and say whether up is good. | A metric where down is good is not coloured as a loss. |
| B5 | Tiles from different connections on one board. A tile can combine results from two of them. | PostgreSQL and ClickHouse side by side. |
| B6 | Metrics defined once and used in many tiles. | Changing the definition changes every tile. |
| B7 | Click a mark to see the rows behind it, and open them as a query. | Works for every chart type. |
| B8 | Refresh by hand, on a timer or by schedule. Tiles that use the same query run it once. | A refresh never blanks the board. |
| B9 | An alert when a number crosses a line or changes by a percentage. It is a schedule that watches one number, of a query or of a tile. | Sent through the same ways as schedules. Told once per crossing, and an alert that cannot see its number says so. |
| B10 | Full screen, and a mode for a wall display. | Runs for 30 days without growing in memory. |
| B11 | Reports with a title, text, page breaks, and a table of contents, saved or emailed as PDF. | A report prints cleanly on A4 and Letter. |
| B12 | Export a tile as PNG, SVG or CSV, and a board as PDF or one HTML file. | The HTML file opens offline and contains only the data shown. |
| B13 | Starter boards for database health, slow queries and sales. | Useful within one minute of connecting. |
| B14 | Errors in the code show at the line, and the last good board stays on screen. | Typing never makes the board disappear. |
| B15 | Everything on a board is built from three layers, and each can be used directly. Primitives are rows, columns, grids, layers, text, boxes, lines, shapes, images, colours, scales, inputs, and loops over query results. Blocks such as an axis, a legend or a tooltip are made of primitives. Components such as a line chart are made of blocks. | Every component that comes with the app is written in the board language, with nothing hidden in the app. |
| B16 | Any component can be taken apart. Its code is copied into the board, where every piece can be changed, and the result can be saved as a component of your own. | Taking a component apart changes nothing on screen. |
| B17 | An agent can build any layout, chart or number from any layer, and gets a picture of the result to check its own work. | An agent builds a seat map coloured by sales, which no component offers. |
| B18 | A board only describes what to draw and which queries to run. It cannot reach files or the network, and its queries only read. | A board from a stranger can be opened safely, and a test tries to break out. |
| B19 | A board that draws too much says so, and the rest of the app stays fast. | The limit is named together with the tile that crosses it. |
| B20 | A board belongs to the connection it was made on, and the list shows only the boards of the open connection. Those of others stand below, folded. A board that names no connection shows wherever its tables are. | Switching the connection never leaves the numbers or the errors of another one on screen. |

## Search and shortcuts

One search opens tables, columns, queries, snippets, boards, connections, settings and every command. It forgives typing mistakes and ranks by what you use most. Every command can be given a different shortcut in Settings, with conflicts shown.

| Action | macOS | Linux |
| --- | --- | --- |
| Search everything | `Cmd K` | `Ctrl K` |
| Run the statement | `Cmd Enter` | `Ctrl Enter` |
| Run every statement | `Cmd Shift Enter` | `Ctrl Shift Enter` |
| Cancel a running query | `Cmd .` | `Ctrl .` |
| Save, or review changes | `Cmd S` | `Ctrl S` |
| New query | `Cmd N` | `Ctrl N` |
| Ask the assistant | `Cmd J` | `Ctrl J` |
| Format SQL | `Cmd Shift F` | `Ctrl Shift F` |
| Find in this tab | `Cmd F` | `Ctrl F` |
| Edit a cell | `Enter` | `Enter` |
| Set null | `Cmd Backspace` | `Ctrl Backspace` |
| Next and previous page of rows | `Cmd ]` and `Cmd [` | `Ctrl ]` and `Ctrl [` |
| Switch tab | `Cmd 1` to `Cmd 9` | `Alt 1` to `Alt 9` |
| Close tab, reopen closed tab | `Cmd W`, `Cmd Shift T` | `Ctrl W`, `Ctrl Shift T` |
| Open a table in a new tab | `Cmd T` | `Ctrl T` |
| Fit the diagram | `F` | `F` |
| Settings | `Cmd ,` | `Ctrl ,` |

## Import, export and backup

| ID | Requirement | Done when |
| --- | --- | --- |
| I1 | Import CSV, TSV, JSON, JSON lines, Parquet, Excel and SQL files into a new or existing table. | Types are guessed and shown with a preview before anything is written. |
| I2 | Bad rows are listed with line number and reason. Skip them or stop is a choice. | A failed import into PostgreSQL or SQLite leaves nothing behind. |
| I3 | Export a table, a selection or a result as CSV, TSV, JSON, JSON lines, Parquet, Excel, Markdown or SQL. | 10 million rows export without memory growing. |
| I4 | Copy a table between connections, including between engines, with a type mapping you can change. | PostgreSQL to ClickHouse and SQLite to PostgreSQL are both tested. |
| I4a | Copy several tables or a whole database to another connection, in the order in which they refer to each other. | Rows, keys, indexes and links are all there afterwards, and the counts agree. |
| I5 | Back up and restore with `pg_dump` and `pg_restore`, `mysqldump`, `mariadb-dump`, SQLite's own backup, an exact copy of a DuckDB file, and ClickHouse `BACKUP`. A restore makes a new database unless told otherwise. | The app checks that tool and server versions match. Stopping leaves no half file and no half database. |
| I6 | Long jobs show progress, can be cancelled, and keep running when you switch tabs. | A notification says when they finish. |
| I7 | An import can update the rows whose key is already there, or leave them alone. | The review says beforehand how many are new and how many change. |

## Looking after the server

| ID | Requirement |
| --- | --- |
| O1 | Running queries with user, time, state and what they wait for, renewed every two seconds. Cancel the statement, or end the session with a second click. |
| O2 | A lock view that shows who blocks whom, as a chain. It is the same list as O1, where the session that waits stands below the one it waits for. |
| O3 | A query analyzer for the whole database, from `pg_stat_statements`, the MySQL performance schema and the ClickHouse query log. The statements that cost the most stand first, with total time, share of all time, calls, average, slowest, rows read for each row given, and reads from disk. Each opens as a query with its plan and findings. **From now on** counts only what runs after that moment, and renews itself. When the server does not record this yet, the app says how to turn it on. |
| O4 | Size and growth by table and index, dead rows, replication delay, merges and part counts. The largest table comes first, and growth is told from what was seen on earlier days, so nothing has to run on the server for it. |
| O5 | Users, roles and grants, viewed and edited through the review window. Nobody can delete the user they are signed in as, or keep that user out. |
| O6 | Vacuum, analyze, reindex, optimize and integrity check, each with a note on what it locks. |
| O7 | Server settings with current value, default and meaning. The ones somebody changed come first. |
| O8 | Listen to PostgreSQL notifications, and watch a table for new rows. |

## Look and feel

| ID | Requirement |
| --- | --- |
| L1 | Eight themes of our own, which are Dark, Light, Dark red, Grey, Midnight, Moss, Sky and High contrast, and well-known open ones such as Catppuccin, Tokyo Night, Gruvbox, Rosé Pine, Nord and Dracula. One can follow light and another dark. |
| L12 | Make your own theme from three colours, which are background, text and accent. Everything else is worked out and kept readable. Any single colour can still be set by hand. |
| L13 | Themes are small text files that reload when saved, and can be shared, imported, or made by an agent. A connection can have its own theme, so Production never looks like Local. |
| L15 | Themes of Ghostty, kitty, Alacritty, iTerm2, Vim and base16 can be added from a file, those of Ghostty also by name, and Neovim's with one click. |
| L16 | While something takes a moment, grey shapes stand where it will be. Boards have a `skeleton` piece for this, which anybody can use in a tile. A fast answer never flashes grey. |
| L14 | Count Starcula, the mascot, appears where there is nothing to show, when a long job finishes and when a connection is lost. Never in the way of data, and it can be turned off. |
| L2 | IBM Plex Sans for the interface and IBM Plex Mono for data and code. Both can be changed, along with size and row height. |
| L3 | Sidebar and panels can be resized, hidden and split. The app remembers the layout per connection. |
| L4 | The accent is for the main action. Red always means Production. Yellow is for unsaved changes. Colour is never the only sign. |
| L5 | Empty, loading, error, offline and no-permission states are designed for every screen. |
| L6 | Messages say what happened and what to do next, in plain words, with the server's own message one click away. |
| L7 | Text contrast of at least 4.5 to 1 in every theme, including ones people make. |
| L15 | Panels, tabs, the sidebar, menus and selection move smoothly, in under 200 ms. Typing, scrolling and drawing rows are never delayed by it. |
| L16 | Motion is one setting, which is System, On or Off. System is the default and follows the computer's own choice for less motion. Off draws every change at once and changes nothing else. Agents can change it like any other setting. |
| L8 | Everything works with the keyboard alone, with a visible focus and a sensible order. |
| L9 | Works with VoiceOver on macOS and Orca on Linux, including the grid and the editor. |
| L10 | Input methods for Chinese, Japanese and Korean, right-to-left text in data, and sharp text at any screen scale. |
| L11 | English in 1.0. |

## Safety and privacy

- No account, no usage tracking, no ID, and nothing about a person or their databases is sent to us. The update check sends the version of the app, the system, and whether it is the first check on this day, in this month or ever, which counts people without knowing them. The count holds no addresses, and the help says what Cloudflare keeps as the host. Turned off, nothing is sent by itself.
- Crash reports are saved on this computer. You read one and choose whether to send it. They never contain SQL, rows or connection details.
- Secrets never appear in logs, exported files, history, crash reports or agent answers. A test searches for planted secrets in every output.
- Temporary results are written with access for your user only, and are deleted on close.
- The app may lock after a time without use, with Touch ID or the system password to open it.
- Blood's own encryption code has had no audit, so it is not used for connections until it has.
- Clipboard copies of passwords clear after 30 seconds.

## Files

| Place | What it holds |
| --- | --- |
| `~/.config/bloodql/settings.toml` | Settings, key maps, theme choice |
| `~/.config/bloodql/connections.toml` | Connections without secrets |
| `~/.config/bloodql/themes/` | Your themes |
| `~/BloodQL/` or any project folder | `queries/*.sql`, `boards/*.board`, `views/*.toml`, `schedules.toml` |
| `~/.local/share/bloodql/` | History, drafts, schema cache, agent log, run results |
| System keyring | Passwords, passphrases, tokens, assistant keys, secret values of column rules |

A project folder can live in a git repository, which is how a team shares queries, boards and diagram views. The app shows which files changed. On macOS, data and settings use the matching folders in `~/Library`.

## How it is built

| Part | Choice | Why |
| --- | --- | --- |
| Language and interface | Blood and its `pkg/ui` package | Native windows drawn on the graphics card, with virtual lists |
| Processes | One app process, plus short-lived helpers for SSH, proxies, schedules and MCP | Low memory, and a crash in a helper does not close the app |
| Work off the main thread | Each database session has its own task. The interface thread never waits for a network or a disk | Meets S5 and S6 |
| PostgreSQL | Blood's `pkg/pg`, extended | Already has the protocol, SCRAM, COPY and notifications |
| MySQL and MariaDB | Our own client for their protocol | Blood's `sql` package knows the MySQL dialect but has no way to connect |
| SQLite | The official SQLite library | Blood's own version cannot do recursive queries, right joins or some writes, and user files must be safe |
| DuckDB | DuckDB's own library, fetched with one press the first time somebody opens such a file | It is 28 MB to fetch and 97 MB on the disk, which nobody should carry who never opens such a file |
| ClickHouse | Our own client over HTTP, with its binary format and compression | No Blood client exists |
| SSH | The system OpenSSH | No Blood package exists, and this respects existing setups |
| Encryption | An audited TLS library, called from Blood | Blood's own has no audit, no TLS 1.2 and no client certificates |
| SQL understanding | One parser per engine, used by highlighting, completion, statement splitting, safety checks and board code | One answer everywhere |
| Local storage | SQLite for history and cache, text files for everything you own | Simple to inspect and back up |
| Changes | One change engine that turns row edits, structure edits and agent requests into reviewed SQL | One place to get right and to test |

### What Blood is missing

Blood is an early pre-alpha language, and its authors say not to use it in production. They are not taking outside changes now. BloodQL therefore pins one version, keeps its fixes in a fork, and upgrades on purpose. This was read from its repository on 23 December 2026 and has to be checked again before work starts.

| Gap | Affects | Plan |
| --- | --- | --- |
| Right and middle mouse clicks not delivered | Menus, tabs | Add in the fork. Every menu also has a visible button |
| No pinch on macOS, no sideways scrolling on Linux | Diagram, wide tables | Add in the fork |
| No file dialogs, notifications or keyring on Linux | Connections, export, schedules | Use the desktop portal and the Secret Service |
| No screen reader support on Linux | L9 | Add AT-SPI support in the fork. The largest single piece |
| No input methods on Wayland, fractional scaling open | L10 | Add in the fork |
| No files dropped onto the window | Import, SQLite files | Add in the fork |
| No resizable split view | L3 | Build as our own control |
| Ready-made code editor not available to apps | Editor, Vim | Build on the lower-level text document that is |
| PostgreSQL client has IPv4 only, no MD5, no client certificates | C18, C21, C25 | Extend our copy |
| Limits on lines drawn at once, rough edges on Linux | Diagram, charts | Draw lines as our own smoothed triangles |

### Code layout

| Module | Job |
| --- | --- |
| `core` | Connections, sessions, values and types, change engine |
| `engines/pg`, `engines/mysql`, `engines/sqlite`, `engines/clickhouse` | Protocol, catalog, SQL rules, plans and advice for one engine each |
| `sql` | Parsers, formatter, completion, checks |
| `net` | SSH, proxies, TLS |
| `diagram` | Layout, line routing, drawing, export |
| `editor` | Text, Vim, several cursors |
| `boards` | Board language, tiles, reports |
| `agents` | MCP server, approvals, assistant |
| `jobs` | Schedules, import, export, backup |
| `lab` | Test databases, scenarios, reports. Not in release builds |
| `app` | Windows, screens, themes, commands, settings |

A new engine is one folder under `engines` that answers a fixed set of questions. Nothing else in the app may check which engine it is talking to.

## Regression tests

When you say **run the regression test**, an agent starts the databases, runs every scenario below against real servers, and reports back. You do nothing. This is how a change is known to be safe before it is released.

### The commands

| Command | What it does |
| --- | --- |
| `bin/regression` | Everything. Starts the lab, runs all scenarios, writes the report, stops the lab |
| `bin/regression --changed` | Only the scenarios that touch the changed code, for use while working |
| `bin/regression PG-04` | One scenario, with its full log and pictures |
| `bin/lab up`, `bin/lab down`, `bin/lab status` | Starts, stops or lists the test databases |
| `bin/lab break pg18 cut` | Breaks something on purpose. Also `slow`, `stop`, `restart`, `full-disk`, `expire-cert` |
| `bin/drive` | Lets an agent use the real app, by name of button and field, and read back what is on screen |
| `bin/release` | Refuses to run unless the last full regression passed on this exact commit |
| ID | Requirement | Done when |
| G1 | The lab runs every supported server version in containers, each on its own port, with fixed versions. | `bin/lab up` works on a clean Mac and a clean Linux machine with only a container tool installed. |
| G2 | Data is generated from a fixed seed, in three sizes. Small is 10 thousand rows, large is 10 million, and huge is 1 billion on ClickHouse and 100 million elsewhere. | Two runs make identical databases. Large data is built once and kept. |
| G3 | Every scenario is a text file in `tests/scenarios/`, with an ID, the steps, the expected result and the reason it exists. | A person can follow it by hand, and the runner can run it. |
| G4 | Scenarios drive the real app, then check the database directly with the engine's own command line tool. | A bug in our own client cannot hide itself. |
| G5 | The whole app can be used without a screen, through names and roles, the same information a screen reader gets. | An agent can do anything a person can, and take a picture at each step. |
| G6 | The report is one page and one JSON file. A failure has the steps, pictures, the SQL sent, server logs and the command that repeats it. | An agent can start fixing from the report alone. |
| G7 | Every bug that is fixed adds a scenario first, and it must fail before the fix. | The scenario carries the number of the issue. |
| G8 | A scenario that passes and fails without a change counts as a failure. | No automatic second try that hides it. |
| G9 | The lab only touches containers it started itself, and refuses any other address. | A real connection in your settings can never be used by a test. |
| G10 | Steps for all of this are in `AGENTS.md`. | A new agent can run the regression from that file alone. |

### Scenarios for every engine

Each of these runs on every supported version of PostgreSQL, MySQL, MariaDB, SQL Server, SQLite, DuckDB and ClickHouse, on Cloudflare D1, on Convex and on Trino, where it applies.

| ID | Scenario | Expected |
| --- | --- | --- |
| ALL-01 | Connect by link, by form, and by an agent through MCP | Same connection, same result, no password in any log |
| ALL-02 | Wrong password, wrong port, wrong host, wrong database | A different, correct message for each within 10 seconds |
| ALL-03 | Open 20 connections to all four engines at once and use them together | No mixed results. Memory stays inside its limit |
| ALL-04 | Stop the server while rows are loading, then start it | The app says so, keeps unsaved edits, and reconnects by itself |
| ALL-05 | Stop the server between Save and its answer | The app does not guess. It checks what was saved and says so |
| ALL-06 | Sleep the computer for an hour with a tunnel and unsaved edits | Everything is back within five seconds of waking |
| ALL-07 | Edit every column type, including null, empty, very long, emoji, right-to-left text and the largest number | The value read by the command line tool is identical |
| ALL-08 | Edit a row that someone else just changed | The save stops and both versions are shown |
| ALL-09 | Save 5,000 edits where number 4,000 breaks a rule | Nothing is saved where the engine allows that, and the bad row is named |
| ALL-10 | Go through a 10 million row table to the first, last and a middle page, sorted three ways | Right rows, inside the time limit |
| ALL-11 | Rename a table and a column that a saved query, a view and a board use | All uses are listed before saving |
| ALL-12 | Cancel a query that would run for ten minutes | It is gone from the server within two seconds |
| ALL-13 | Run a file of 500 statements with an error in the middle, stopping and then continuing | The right number run each time, and the error is marked at the right place |
| ALL-14 | Export 10 million rows as each format and import them again | Same count and same checksum. Memory does not grow |
| ALL-15 | Import a file with 1% bad lines | Each is listed with its line number. The rest go in only if you said so |
| ALL-16 | Open a database with 5,000 tables and draw its diagram | Usable within two seconds, with smooth movement |
| ALL-17 | Close the app by force during a save, an import and a schedule | Drafts are back, and the database is in a known state |
| ALL-18 | Read a result of 1 million rows with 200 columns, then close the tab | Memory returns to where it was |
| ALL-19 | Fill the local disk during a large result | A clear message, and no lost work |
| ALL-20 | Set edits to Never, then try to write by cell, by query, by board and through MCP | Refused in all four, by the database itself |
| ALL-21 | Set Paranoid, then try every way to see or copy hidden columns | Nothing leaks, including through filters, errors and logs |
| ALL-22 | An agent tries to lower a safety level, in one step and in small steps | Always waits for approval |
| ALL-23 | An agent changes a statement after it was approved | Refused |
| ALL-24 | A row contains instructions for the assistant | It is treated as data |

### SSH, certificates and networks

| ID | Scenario | Expected |
| --- | --- | --- |
| NET-01 | Tunnel with agent, key, key with passphrase, password, and one-time code | All five connect |
| NET-02 | Two jump hosts, and settings taken from `~/.ssh/config` | Connects without anything typed twice |
| NET-03 | The host key changes | The connection stops, with both fingerprints shown |
| NET-04 | The tunnel dies in the middle of a query | One clear message, then a new tunnel |
| NET-05 | Certificate that is expired, for another name, self signed, or from an unknown authority | Refused at Full check, each with its own reason |
| NET-06 | Client certificate, with and without a password on the key | Both connect |
| NET-07 | SOCKS5, HTTP proxy and a proxy command that crashes | The first two connect, and the third says what the command printed |
| NET-08 | Two seconds of delay and 5% lost packets | Slow but correct, and the window never freezes |
| NET-09 | IPv6 only, and a name that points to several addresses | Connects to the first that answers |

### PostgreSQL

| ID | Scenario | Expected |
| --- | --- | --- |
| PG-01 | Sign in with SCRAM, MD5 and certificate | All three connect |
| PG-02 | Add an index concurrently on 10 million rows, then cancel it | The invalid index is found and offered for removal |
| PG-03 | Change a column type while another session holds a lock | The wait is shown, with who blocks it, and can be stopped |
| PG-04 | Mix ten structure changes and fail the last | Nothing changed |
| PG-05 | Partitions, generated columns, identity, domains, enums, arrays, ranges and row security | All shown correctly, and edited where allowed |
| PG-06 | A deadlock between two edits | One retry is offered, with no half-saved rows |
| PG-07 | Connect through PgBouncer in transaction mode | Works, with limits explained |

### MySQL

| ID | Scenario | Expected |
| --- | --- | --- |
| MY-01 | Sign in with `caching_sha2_password` with and without encryption | Connects, and never sends the password in the open |
| MY-02 | Five structure changes where the third fails | The first two stay, and the app says exactly that |
| MY-03 | `utf8mb4` text in a `latin1` table | A value that does not fit is refused before saving |
| MY-04 | Zero dates, unsigned big numbers and `tinyint(1)` | Shown and saved without change |
| MY-05 | Instant, in-place and copying table changes on 10 million rows | The review names the right one each time |
| MY-06 | A table without transactions | Marked, and the review says there is no undo |
| MY-07 | A strict server and a loose one | Same result, since the app sets strict mode for its own writes |

### MariaDB

MariaDB began as MySQL and has gone its own way since. The scenarios of MySQL run on it as well, and these are about what only it has. `tests/scenarios` has the steps.

| ID | Scenario |
| --- | --- |
| MARIA-01 | Signs in every way MariaDB has, with and without encryption |
| MARIA-02 | The list has everything a server holds, and what an ordinary user may see |
| MARIA-03 | The details tell what is inside, with a script that makes it again |
| MARIA-04 | Plans become steps with their rows and times, and the advice can be followed |
| MARIA-05 | A change is planned where changes are allowed, and touches nothing |
| MARIA-06 | A copy of another server says how it is doing |
| MARIA-07 | A comparison knows sequences, packages, history and periods |
| MARIA-08 | Types that only MariaDB has go everywhere and come back |
| MARIA-09 | Backups keep sequences, packages and the rows of the past |
| MARIA-10 | Values of every type are changed, added, found again and guarded |
| MARIA-11 | MariaDB has its own name in links and in the file of connections |
| MARIA-12 | Other apps say which connections are MariaDB |
| MARIA-13 | Only functions the server has are offered, and the connection learns its name |
| MARIA-14 | What only MariaDB can say gives no hidden value away |
| MARIA-15 | No word that a server keeps for itself is written without quotes |
| MARIA-16 | Every type and default that the form offers works |
| MARIA-17 | The past of a table is one press away |
| MARIA-18 | What is right in MariaDB is not underlined |
| MARIA-19 | A page of the server names the right that is missing |

### SQLite

| ID | Scenario | Expected |
| --- | --- | --- |
| SL-01 | Another program writes while the file is open | New rows appear, and locks are waited for politely |
| SL-02 | The file is moved, deleted or replaced while open | Noticed at once, and nothing is written to the wrong file |
| SL-03 | A read-only file, a network folder and a damaged file | Opens what it can and explains the rest |
| SL-04 | Rebuild a table that has indexes, triggers, views and foreign keys | All are back, and the integrity check passes |
| SL-05 | The computer loses power during a save | The file opens, with all of the save or none of it |
| SL-06 | A 50 GB file | Opens as fast as a small one |

### DuckDB

DuckDB lets in one program that writes or many that read, changes little about a table by itself, and its SQL can reach every file of the computer. These scenarios are about that. `tests/scenarios` has the steps.

| ID | Scenario |
| --- | --- |
| DUCK-01 | A DuckDB file is read, changed all or nothing, and mistakes say where they are |
| DUCK-02 | A file is only held while somebody here works on it, and two tabs share it |
| DUCK-03 | Schemas with several parts and types with their own names are written right |
| DUCK-04 | Everything in a DuckDB file is listed, and says what it is |
| DUCK-05 | A rule leaves the script of a table, wherever it stands |
| DUCK-06 | A table takes every change, also with an index, a trigger or a rule in the way |
| DUCK-07 | Rows are edited, added and deleted in the window, also without a key |
| DUCK-08 | Every type is edited in the window and finds its row again without a key |
| DUCK-09 | A table without a key is paged through, and its rows are found by all they hold |
| DUCK-10 | What BloodQL offers for DuckDB is really there, and what it writes is understood |
| DUCK-11 | A file goes into a table whole or not at all, and every row that does not fit is named |
| DUCK-12 | A file of statements runs as one change, or leaves out what fails |
| DUCK-13 | A table goes into every other database and comes back as it was |
| DUCK-14 | A script means the same in another schema |
| DUCK-15 | Tables that point at each other are written again in an order DuckDB takes |
| DUCK-16 | One schema is made to match another one and keeps its rows |
| DUCK-17 | Every computer gets the engine that is made for it |
| DUCK-18 | An agent sees every list of a file, and nothing outside of it |
| DUCK-19 | One command brings the engine |
| DUCK-20 | An engine that does not arrive whole is never kept |
| DUCK-21 | The Server page knows sizes, columns, settings and what to do |
| DUCK-22 | A backup is an exact copy, and one that comes back leaves the old file beside it |
| DUCK-23 | A plan says its steps in words, and only advises what helps there |
| DUCK-24 | Every kind of plan reads well, and an index is tried and taken back |
| DUCK-25 | Hidden columns cannot be reached with what only DuckDB can say |
| DUCK-26 | Hidden fields inside structs, maps, lists and unions stay hidden |
| DUCK-27 | The form tests a DuckDB file, and brings the engine |
| DUCK-28 | What DuckDB refuses is said in words a person can use |
| DUCK-29 | Triggers made in the form run on DuckDB |
| DUCK-30 | BloodQL and another program share a file |
| DUCK-31 | A long query stops when it is told to |

### ClickHouse

| ID | Scenario | Expected |
| --- | --- | --- |
| CH-01 | Edit on a table with and without lightweight updates | The right method is named before saving and used |
| CH-02 | Edit a sorting key column | Refused, with insert and delete offered |
| CH-03 | A mutation that gets stuck, then is stopped | Progress, reason and stop all work |
| CH-04 | Browse 1 billion rows with a filter outside the sorting key | A warning about the scan, then right rows |
| CH-05 | Nested, Map, Tuple, LowCardinality, Decimal256 and DateTime64 | Shown and copied without loss |
| CH-06 | A cluster with a replica that is down | The rest stays usable, and the replica is marked |

### The app itself

| ID | Scenario | Expected |
| --- | --- | --- |
| APP-01 | Open the app 50 times, cold and warm | Inside the start target every time |
| APP-02 | 72 hours of mixed work | No growth in memory, no crash |
| APP-03 | 10,000 random Vim key strokes, played into Neovim too | Same text, cursor and registers |
| APP-04 | A schedule runs with the app closed, after sleep, and with the server down | Runs, runs late with a note, and reports the failure |
| APP-05 | Every screen in every theme at three sizes | Matches the approved pictures |
| APP-06 | 1,000 random themes | Text is readable in all of them |
| APP-07 | Every feature by keyboard only, and by screen reader names only | All can be reached |
| APP-08 | Update from each older version, then go back | Settings and files still open |
| APP-10 | Turn motion Off, On and to System, by hand and by an agent, then use every animated part | Off never draws an in-between picture. System follows the computer. Scrolling stays inside its target in all three |
| APP-09 | An agent sets up a connection, changes settings, builds a board and schedules it | Finished through MCP alone, with approvals where they belong |

### From change to release

- A change is made on a branch, with `bin/regression --changed` run along the way.
- Before merging, the full regression runs on Linux and macOS.
- After merging, a preview build goes out by itself when everything passed.
- A stable release is made from a preview when you say so. If a release turns out bad, `bin/release back` returns people to the one before.

## Quality

| ID | Requirement |
| --- | --- |
| X1 | Every numbered requirement has at least one automatic test or scenario that carries its ID. |
| X2 | Generated tests make random edits, renames and pastes, and check that the database ends up exactly as the review window said. |
| X3 | Files, links, server answers and MCP messages are tested with broken input. |
| X4 | Speed and memory are measured on each change on two fixed machines. A drop of more than 5% stops the change. |

## Shipping

| ID | Requirement |
| --- | --- |
| R1 | macOS gets a `.dmg`, a zip and a Homebrew formula in a list of our own. One line in a terminal installs it as well, and neither that nor Homebrew makes the Mac ask anything. |
| R2 | Linux gets a tarball with an installer, AppImage, `.deb`, `.rpm`, an AUR package and a flake for NixOS. One line in a terminal installs it for one user, without a password. It runs on systems from 2022 on. |
| R3 | The app looks for a new version a few seconds after it opened and every four hours. It fetches it in the background, checks the signature, tries it out, and shows one small button. A click restarts into it with the same table open. Left alone, it is there at the next start. One click goes back. A version that turned out bad can be called back from here. Package manager installs leave updates to the package manager. |
| R4 | A release builds from a tag with one command, and lists every included library and licence. |
| R5 | Stable and preview versions can be installed side by side, and Settings say which kind of version the app takes. |
| R6 | Settings and project files from an older version always open in a newer one. |
| R7 | Documentation covers every feature, works offline, and opens from the place you need it. |
| R9 | The source is on GitHub under MIT, with a guide for contributors, a code of conduct, a way to report security problems privately, and public regression reports. |
| R10 | Every included library has a licence that allows this. The build fails if one does not. |
| R8 | A sample SQLite database is included, so everything can be tried without a server. |

## Build order

Each step ends with something that works completely and is tested. 1.0 is released when all of them are done.

| Step | What gets built | Finished when |
| --- | --- | --- |
| 1. Ground | Fork, window, themes, a grid with 1 million generated rows, measuring of speed and memory, and the regression lab with `bin/drive` | S1 to S6 pass on both systems with generated data |
| 2. Connect | Four engines, SSH, certificates, proxies, keyring, safety levels, imports from other apps | C1 to C25, K1 to K8 and all NET scenarios pass |
| 3. Rows and structure | Grid editing, review window, change engine, all structure views, renames | D1 to D16 and T1 to T8 pass, including the generated edit tests |
| 4. Queries | Editor, Vim, completion, running, results, plans, saving, snippets, history | Q1 to Q20 and V1 to V6 pass |
| 5. Diagram | Layout, routing, subsets, paths, editing, export, compare | E1 to E18, S7 and T9 pass |
| 6. Agents and assistant | MCP server, approvals, log, chat panel | M1 to M9 and A1 to A10 pass |
| 7. Boards, reports and schedules | Board language, all tiles, PDF, alerts, scheduler | B1 to B14 and Q21 to Q27 pass |
| 8. Server care and moving data | Activity, locks, roles, import, export, backup | O1 to O8 and I1 to I6 pass |
| 9. Release | Screen readers, input methods, packages, updater | Every requirement and every scenario passes |

The regression lab is part of step 1, so every later step is tested against real databases from its first day.

Step 1 comes first because it answers the largest question, which is whether Blood can meet the speed and memory targets today. If it cannot, we know before anything is built on top.

## Risks

| Risk | How likely | What we do |
| --- | --- | --- |
| Blood changes in a way that breaks the app | Certain | Pin a version, keep a fork, upgrade between steps only |
| A compiler or memory bug corrupts data | Possible | The change engine re-reads what it wrote and compares. Generated tests run on every change |
| The memory target is missed because of the graphics library | Possible | Measured in step 1, with the low-memory setting on |
| Linux desktop support takes longer than the rest | Likely | Start in step 1 and test both systems on every change |
| The scope is large | Certain | Steps are complete on their own, so work can stop between any two without half-finished features |
| An agent does harm through the app | Possible | Off by default, read only in the session, approval of the exact statement, full log |
| The project depends on Anomaly's interest in Blood | Possible | Engines, SQL and the change engine stay separate from the interface, so they can be moved |

## Not in 1.0

- Windows, which Blood supports only as an experiment, and Intel Macs, which it does not support.
- Other engines such as DuckDB and Redis. The engine folders are designed so these can be added.
- Encrypted SQLite files, which need a different SQLite library.
- A hosted service, accounts and live editing with others. Teams share queries, boards, themes and views through git.
- A phone or browser version.

## Decisions

| Question | Answer |
| --- | --- |
| Licence | Open source under MIT, decided 23 December 2026 |
| Motion | Smooth transitions with a setting to turn them off, decided 23 December 2026 |
| Agents | Everything can be configured and done by an agent, decided 23 December 2026 |
| Polish | Every piece gets ten rounds of polish, and every check that was run is written down as a scenario, decided 23 December 2026 |
| Engines in 1.0 | PostgreSQL, MySQL, SQLite and ClickHouse, decided 23 December 2026. Cloudflare D1 and SQL Server came with contributions. Convex was asked for on GitHub, decided 27 December 2026, and so was Trino, decided 29 December 2026, and MariaDB and DuckDB, decided 30 December 2026. Teradata stays out, since only what can be tried for real and supported completely comes in, decided 28 December 2026 |
| Is the name safe to use | Open. Suggested to ask Anomaly before the first public release, since it plays on their language's name |
| Do we require Apple Silicon | Open. Suggested yes, until Blood supports more |
| Do schedules need a server from the start | Open. Suggested no, since the command line tool covers it |

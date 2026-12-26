# BloodQL for Windows

The Windows version of BloodQL: a SQLite studio with a native window, written only in
[Blood](https://blood-lang.org). The window is drawn with Blood's own `ui` toolkit (Win32,
Direct3D 12, DirectWrite) and the SQLite engine is Blood's own `bsqlite`, so nothing in it is C
of our own and there is no Electron or web view underneath.

![BloodQL for Windows](docs/screenshot.png)

## What it does

- Opens any SQLite file, creates new ones, and opens a small sample database on first launch
  (`%USERPROFILE%\BloodQL\sample.db`)
- Browses databases in a folder, with Up to walk the drive
- Lists tables and views of the open database as a schema sidebar; a click runs
  `SELECT * FROM "name" LIMIT 200`
- Runs SQL in the editor: `SELECT`, `WITH`, `VALUES`, `PRAGMA`, `EXPLAIN` fill the result grid,
  anything else is executed and reports changes and rows
- Results grid with typed colours: integers blue, real numbers amber, `NULL` muted, blobs green;
  values are clipped to keep wide rows readable
- Error banner for failed statements, status footer with rows, columns and time
- `Export CSV` writes the shown result next to the database as `bloodql-export.csv`
- `New table` panel creates a table from a name and comma-separated column definitions
- Recent statements strip: click one to put it back in the editor and run it again
- Keyboard: `F5` or `Ctrl+Enter` runs the statement, `Ctrl+A` selects the editor text

![Running a query](docs/screenshot-results.png)

## Build it

Needs the same things Blood on Windows needs:

- 64-bit Windows 10 or 11 on x86-64
- [Blood 0.0.23 for Windows](https://github.com/anomalyco/blood/releases/download/v0.0.23/blood-0.0.23-windows-x86_64.zip),
  unpacked and its `bin` folder on `PATH`
- LLVM 16+ (`clang.exe` and `lld-link.exe`) on `PATH` or found by Blood, plus the MSVC CRT and a
  Windows 10/11 SDK (Visual Studio Build Tools with the C++ desktop workload)

From this folder:

```powershell
bin\build.ps1        # builds build\BloodQL.exe
bin\run.ps1          # builds and opens it
bin\run.ps1 C:\data\shop.db   # opens your database instead of the sample
```

or directly:

```powershell
blood build bloodqlwin.main -o build\BloodQL.exe
.\build\BloodQL.exe
```

Tests:

```powershell
blood test app/sql_tests.blood
```

## What is in here

- `app/` is the application
  - `model.blood` is the state the window shows and the messages it sends
  - `sql.blood` is the SQLite work: running statements, reading the schema, CSV output, the starter data
  - `main.blood` is the window: draw, update, and the file browser
  - `sql_tests.blood` holds the unit tests
- `workspace.blood` ties the app to the window toolkit at Blood 0.0.23
- `pkg/` is Blood's `ui` toolkit and its dependencies from the 0.0.23 release, vendored so the
  project builds without fetching packages. `pkg/ui/win/` is the Windows shell: D3D12, DirectWrite,
  Win32 and UIA.

The window toolkit is pinned at 0.0.23 because that is the release this version was built and
tested with.

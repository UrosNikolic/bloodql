# Use it from a terminal

`bloodql --help` lists everything.

## Open something

```
bloodql shop.db
bloodql shop.duckdb
bloodql report.sql
bloodql shop.dbml
bloodql postgres://ana@db.example.com/shop
```

Or right-click a SQLite, DuckDB, SQL or DBML file and open it with BloodQL.

## Print a saved query

```
bloodql query "Late orders" --on Shop
bloodql query "Late orders" --on Shop --set country=DE --as csv
bloodql query "Late orders" --on Shop --to late.parquet
```

A query that belongs to a connection does not need `--on`. The output can be a table, CSV, JSON, Excel or Parquet, and it goes into other programs like any other output.

It only reads. A connection lets a terminal in once you turn on Saved queries from a terminal under All protection settings.

## Links

`bloodql://open?connection=Shop&table=orders` opens the app at a table, also from a wiki or a chat. It says where it leads first and runs nothing by itself. Copy link in the menu of a table makes one.

## On a Mac

The program is inside the app. This gives it a short name.

```
sudo ln -s /Applications/BloodQL.app/Contents/MacOS/BloodQL /usr/local/bin/bloodql
```

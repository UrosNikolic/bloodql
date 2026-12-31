# Work with DuckDB

Open a `.duckdb` file with Open a file under Add a database, from a terminal or from your file manager. The first time, BloodQL offers DuckDB's own engine. It is one click and 28 MB, it comes straight from DuckDB, and it stays on this computer.

`bloodql get duckdb` brings it without the window, for agents and scripts.

## Your file stays free

DuckDB lets in one program that writes, or many that read. BloodQL holds the file only while something runs, so your notebook or script gets in right after. When another program has the file open for writing, BloodQL tells you which one.

## Rows

Lists, structs, maps and unions are written as JSON, such as `["nuts", "floral"]` or `{"level": "dark", "minutes": 11}`. They open as a tree, and you edit them in that form. A table without a key can be edited too, as long as the row is there only once.

## Tables

DuckDB itself can change little about a table that has an index, a link or a rule. BloodQL writes the table again in one change, with all of its rows, indexes, triggers and notes, so every change on the Structure page works. Either all of it arrives or none.

Triggers run after a change. For new and deleted rows they run for every row or once for the statement, and for changed rows once.

## Files beside the database

A query reads CSV, Parquet and JSON files by their path.

```
select country, count(*)
from '~/Downloads/customers.csv'
group by all
```

`create table customers as from '~/Downloads/customers.csv'` keeps them. Import does the same with a preview, and names every row that does not fit.

## Slow queries

Explain draws the plan, and measured it adds the rows and the time of every step. An index only helps DuckDB to find single values, so the advice stays quiet where a scan is as fast.

## Size and maintenance

Space shows what every table and column takes, and how it is packed. Analyze counts the values for better plans. Write the log into the file moves changes that still wait beside the file into it.

## Backups

A backup is an exact copy of the file. When one comes back, the file that was there stays beside it.

## Agents

An agent reads the tables of the file and nothing else. It cannot open other files, attach databases or load extensions, although SQL in DuckDB can do all of that.

## Good to know

- BloodQL uses DuckDB 2.0.1 and opens files from version 1.1 on
- A file that DuckDB 2 has made may not open in version 1
- A table that links to itself takes only the changes DuckDB can make on its own
- Links that delete along do not exist in DuckDB, so a copy from another database leaves that part out and says so

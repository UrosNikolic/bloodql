# Write SQL

`{new_query}` starts a query. It is saved while you type, and earlier versions are kept.

- `{run}` runs the statement you are in
- `{run_all}` runs all of them
- `{format}` lays the SQL out
- `{comment}` turns lines into a comment
- `{find}` finds, and `{replace}` replaces

## Names

Tables and columns are suggested while you type, and joins come with their conditions. A table comes with an alias, so `orders` is written as `orders o`. Settings turns that off under Queries. A name that does not exist gets a line under it. `{next_spot}` goes to the next one and `{fix}` corrects it.

## Results

Each statement has its own result. Sort, filter and copy them like a table, and edit them when they come from one table with its key. See them as a chart, or keep one and compare it with the next run.

## Values you ask for

Write `:name` in the SQL and BloodQL asks for it before it runs. Give it a type and a usual value, and both are kept in the first lines of the query, as in `-- :since date = 2026-01-01`. On SQL Server `@name` works the same way, unless the script declares it.

## Transactions

Commit by hand in the menu of the editor keeps a transaction open. Commit and Roll back stay in view until you choose one, and closing the tab asks first.

## Before something goes wrong

An `update` or `delete` without a `where` asks first and shows how many rows it would touch. Stop ends a query on the server, not only on your screen.

## Folders, snippets and history

Queries are plain files in the config folder, so they fit into Git. Folders keep them in order, and the history knows every statement that ran. A query can belong to a connection, and Run on another connection tries it elsewhere.

A query in the folder `Snippets` is a snippet. Type its name and press Tab. Fields to fill in are written as `${1:table}`, and `$0` is where you end up.

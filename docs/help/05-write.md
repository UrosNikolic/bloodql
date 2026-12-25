# Write SQL

`{new_query}` starts a query. It is saved while you type, and earlier versions are kept.

- `{run}` runs the statement you are in
- `{run_all}` runs all of them
- `{format}` lays the SQL out
- `{comment}` turns lines into a comment
- `{find}` finds, and `{replace}` replaces

## Names

Tables and columns are suggested while you type, and joins come with their conditions. A name that does not exist gets a line under it. `{next_spot}` goes to the next one and `{fix}` corrects it.

## Results

Each statement has its own result. Sort, filter and copy them like a table, and edit them when they come from one table with its key.

## Values you ask for

Write `:name` in the SQL and BloodQL asks for it before it runs.

## Folders, snippets and history

Queries are plain files in the config folder, so they fit into Git. Folders keep them in order, snippets keep the pieces you use often, and the history knows every statement that ran.

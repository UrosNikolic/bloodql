# Change rows

Double-click a value, or press Enter or F2 on it, and type. Nothing reaches the database yet. What you changed is marked, and waits.

- `{add_row}` adds a row
- `{copy_row}` duplicates the row
- `{fill}` fills the value down through the rows you selected
- `{null}` sets it to null
- Paste cells from a spreadsheet right into the rows

## Save

`{review}` shows every change, with the old and the new value and the SQL. Save sends them together. On PostgreSQL, SQL Server and SQLite, and for rows on MySQL, none of them stays if one fails. ClickHouse runs them one after another, and those before a mistake stay.

## Values of every kind

Lists such as enums and foreign keys can be searched. A text of several lines and JSON open in a window of their own, where Edit changes them line by line. Dates have a calendar, and binary values can be saved as a file. Empty and null are two different things and look different.

## Somebody else was faster

If a row was changed in the meantime, the save stops and shows both versions. You decide which one stays.

## Undo

Until you save, `{undo}` takes back one change after the other, and `{redo}` does it again. Deleting ten rows at once is one change. Changes to tables go back the same way.

## When a table cannot be edited

BloodQL says why. The connection may only read, or the database may not allow you to. When a right is missing you get the grant to send to somebody who can give it.

A row can be changed when something tells it apart from its copies. That is a primary key, or a unique index over columns that are never empty. A table without either still takes new rows.

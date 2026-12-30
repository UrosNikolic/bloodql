# Look at rows

Click a table and its rows are there. Scroll as far as you like, even through millions of them.

- `{go_row}` goes to a row by its number
- `{first_rows}` and `{last_rows}` go to both ends
- `{row}` shows the whole row beside the table, and Escape closes it
- `{filter}` goes to the filter
- `{follow}` opens the row a foreign key points to, and `{back}` goes back

## Several tables at once

`{table_tab}` or the plus beside the name opens another table in a tab of its own. So does a click on a table in the sidebar with Ctrl held, or Cmd on a Mac, and a click with the mouse wheel. Every tab keeps its filter, its order and the row you were at. `{next_tab}` and `{tab_before}` go from one to the other, `{close_tab}` closes one, and `{reopen}` brings it back.

A click on a table that is open already goes to its tab. Drag a tab out of the window and it becomes a window of its own. The same tabs are open when you come back the next day.

To see an order and its customer at once, right-click the value and choose Open the linked row in a new tab.

## Filter and sort

Click the name of a column to sort. Write a filter above the rows, such as `total > 100 and status = 'paid'`. It suggests columns, comparisons and values as you type, Tab or Enter takes one, and Ctrl Space shows all of them. For dates, write a day such as `created_at > '2026-12-28'`, or press the button in front of the filter and choose is in the last. Or right-click a value and choose Only rows with this value. Filters you use often can be kept for the table. Then sort by this in the menu of a column sorts by several.

## Find a value anywhere

Right-click a value and choose Find in every table. It reads one table at a time, changes nothing, and opens the rows it finds.

## Watch a table

Choose Watch for new rows in the menu of a table and new rows come in on top while you look.

## Columns

Drag the edge of a column to make it wider. Drag its name to move it, keep the first ones in place while the others scroll, or choose which ones you see with Columns below the rows. BloodQL remembers it for every table.

## Values the way you read them

A UUID kept in bytes shows as a UUID by itself, and the shapes of MySQL and PostGIS show as text, with the longitude first as in GeoJSON. For the rest, right-click the name of a column and choose Show as. Cents become `1,250.50 EUR`, a number of seconds becomes a time in UTC, and a number of bytes becomes `1.5 MB`. The database stays as it is.

You type, filter and copy these values the same way. The review before saving reads the same way, and Show SQL has what will be stored.

For a format of your own choose Make your own in the same menu, or ask your agent. It is a small file, and the table follows as soon as you save it. This one gives a word to every status, and you pick from them when you edit.

```
columns = "orders.status"

[words]
0 = "New"
1 = "Paid"
2 = "Sent"
```

Instead of words a file can say `show = "money 2 column currency"`, `show = "time ms"`, `show = "size"` or `show = "uuid swapped"`. In `columns`, `*_minor` means every column that ends like that. With `connections` and `engines` a format is only for some databases.

## Take some along

Select cells and copy them, or choose Copy row as for CSV, JSON, Markdown, an insert or a list for `in`. With several numbers selected you see their count, sum and average.

## The rest of a table

Structure beside Rows shows its columns, indexes, keys, triggers and the script that makes it.

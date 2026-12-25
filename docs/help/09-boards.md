# Build a board

A board is a few lines of text. Each tile has a kind, a title and a query.

```
number "Revenue" {
  format usd
  sql select date(created_at), sum(total) from orders group by 1 order by 1
}
bar "Orders by country" {
  width 8
  sql select country, count(*) from orders group by 1
}
```

SQL ends with its line. Longer SQL, or a brace behind it, needs braces of its own as in `sql { … }`.

The board changes while you type. The width counts twelfths, the height is in points. Drag tiles to move them and pull their edges to resize them. New board offers a few that are ready, for sales, for the health of the database and for slow queries.

## Kinds of tiles

- `number` takes one value, or rows of time and value, which also gives it a trend
- `line`, `area`, `bar` and `stacked` take a place and one or more amounts
- `pie` and `funnel` take a name and an amount
- `scatter` takes two numbers, then maybe a size and a name
- `heat` takes a row, a column and an amount
- `retention` takes a group, how much later, and an amount
- `table` takes any rows, and `words "Costs"` is a heading

## Filters for the whole board

```
filter since "Since" { dates 30 }
filter country "Country" { sql { select distinct country from orders order by 1 } }
line "Orders" {
  sql select day, count(*) from orders where day >= :since [[ and country = :country ]] group by 1
}
```

What stands in `[[ ]]` is left out while the filter says All.

## Compare and set a target

```
number "Revenue" { target 50000; good up; sql { select this_month, last_month from sums } }
```

With two values it shows the change. `good down` turns the colours around, for costs and errors.

## Write a number once

`metric revenue sum(total - refunded)` stands once on the board, and `{revenue}` in any query puts it there.

## Several databases

```
line "Orders and visits" {
  from "Shop" { sql { select day, count(*) as orders from sales group by 1 } }
  from "Events" { sql { select day, count(*) as visits from pages group by 1 } }
}
```

Rows with the same first cell become one.

## Look closer

Click a bar, a point or a number to see the rows behind it, and open them as a query.

## Keep it fresh

Write `board "Sales" refresh 5m` and it reads again every five minutes. `{wall}` fills the screen.

## Send it

A board can be saved as PDF, PNG or one HTML file that opens anywhere, and a tile also as SVG or CSV. A schedule sends it by itself, and an alert tells you when a number crosses a line.

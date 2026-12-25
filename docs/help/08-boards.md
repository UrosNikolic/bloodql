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

The board changes while you type. The width counts twelfths. Drag tiles to move them and pull their edges to resize them.

## Kinds of tiles

`number`, `line`, `area`, `bar`, `pie`, `table`, `funnel`, `heat`, `scatter` and more. Type a kind and see it, or let an agent build the board for you while you watch.

## Anything else

Tiles are made of rows, columns, boxes, shapes and text, and you can write your own from the same parts.

## Keep it fresh

Write `refresh 5m` for the board and it reads again every five minutes. `{wall}` fills the screen. A board can also be sent on a schedule.

# Draw your own tiles

Everything on a board is made of a few pieces, and you can use them directly. `card` puts a frame with a title around whatever is in it.

```
card "Seats" {
  width 6
  sql select seat_row, seat_number, sold from seats order by 1, 2
  layer {
    for r in rows {
      box x (r[1] * 24) y (r[0] * 24) w 20 h 20 radius 5 fill ramp(r[2] / 100) tip "{r[2]} sold" behind r
    }
  }
}
```

## Pieces

- `row`, `column`, `layer` and `box` hold other pieces, with `gap` and `pad` between them
- `text "Hello"` takes `size`, `weight`, `color` and `align`
- `stroke` is a line, `shape` a filled area, `arc` a part of a circle and `dot` a point
- `tip "Text"` on any piece shows under the pointer, and `behind r` opens the row on a click

## Values

- `rows` are the answers, `r[0]` is the first cell and `r.country` the one called country
- `let a = 5` names a value, and `let twice(n) = n * 2` makes a function
- `for`, `if` and `else` work as you expect
- `sum`, `avg`, `min`, `max`, `len`, `round`, `sort`, `group` and more are there
- `format(v, "usd")` writes a number, and there are `eur`, `gbp`, `percent`, `compact`, `bytes` and `ms` too

## Colours

`accent`, `good`, `bad`, `dim` and `line` follow the theme. `palette(i)` gives eight that can be told apart, and `ramp(k)` goes from faint to strong.

## Use it again

```
component seat {
  prop taken no
  box radius 5 fill if(taken, "accent", "line")
}
```

Then `seat taken yes` is a piece like any other. Take apart on a tile writes out the code of a ready one, so you can start from a bar chart and change what you like.

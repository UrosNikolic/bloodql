# MAP-13 Names are whole at every zoom

**Steps.** Open a schema with tables such as `gift_cards`. Zoom in to 200%, with Names, Keys and All columns.

**Expected.** Every letter is drawn whole, with the tails of g, p and y and the underscore, in table names and in columns.

**Why it exists.** The strip a name sits in did not grow with the zoom, so everything under the line was cut away.

**Checked by.** `bin/measure`

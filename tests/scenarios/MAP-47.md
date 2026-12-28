# MAP-47 Show in the diagram goes to the table the first time, too

**Steps.** Connect, and without opening Schema right-click a table and choose Show in the diagram. Do the same on Convex with `_storage`.

**Expected.** The diagram opens with that table chosen and in view, close enough to read. Letting go of it before the diagram is there leaves the whole diagram on screen.

**Why it exists.** The diagram was still loading when the table was chosen, so it opened as a whole and nothing was chosen.

**Checked by.** `app/map.blood`

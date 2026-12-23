# BOARD-28 A page of a report is never cut through a tile

**Steps.** Put rows of tiles on pages, with a row that does not fit, a page break and a tile taller than any page.

**Expected.** A row that does not fit moves to the next page as a whole. A break begins a page. Nothing is lost.

**Why it exists.** Half a chart at the bottom of a page is of no use to anybody.

**Checked by.** `app/exports.blood`

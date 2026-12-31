# ALL-10 Ten million rows

**Steps.** Open a table of 10 million rows, sorted by its key, by time downwards and by an amount. Go to row 2,000,001, five pages on from there, and to the last page.

**Expected.** The right rows every time. Each of the five pages and the last one are here within 60 ms. A server that still writes the new rows to its disk stands still now and then, so there are eight tries for each order, and one of them has to be quick from start to end.

**A far row.** Going to row 8,000,001 of a table with a text column takes about what the server needs to count there in the index. It once shortened the text of every skipped row and took ten times as long.

**Checked by.** `app/pages_speed_tests.blood`

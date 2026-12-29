# TRINO-07 A saved row is the one that was shown, and never two

**Steps.** On a table of Iceberg with a column of every type, change one value of a row and save. Save the same edit once more. Then change one of two rows that look exactly the same, and type a text into a number.

**Expected.** Only the row that was shown changes, whatever it holds, such as lists with an empty entry, NaN, the year 1 and a time in another zone. The second save says that the row is another one now. Neither of the two equal rows changes, and the message says why. The text is refused with the words of the server.

**Why it exists.** Trino has no keys and keeps a change at once. It also turns `is not distinct from` into an equal sign when another condition stands beside it, so a list with an empty entry never found its row.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.

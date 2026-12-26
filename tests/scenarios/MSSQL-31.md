# MSSQL-31 Positions in a tree and shapes are read as SQL Server writes them

**Steps.** Select `hierarchyid` values of every length, at both ends of each, and 4,000 made at random. Select every kind of `geometry` and `geography`, empty ones, nested ones, curves, with height and measure, 4,000 random points and 3,000 round areas. Beside each, select what the server's own `ToString()` says.

**Expected.** Every value equals the server's text. A shape in another coordinate system than the usual one starts with `SRID=27700;`. The types are called `hierarchyid`, `geometry` and `geography`.

**Why it exists.** They were shown as long hexadecimal numbers, which nobody can read.

**Checked by.** `app/sqlserver_tests.blood`

The server's .NET takes some decimals for the number next to them, and then writes seventeen digits. A shorter text would move the point by its last bit when it comes back, so the text has to equal the server's to the letter, also for numbers far from one.

A number can also end exactly between two texts of seventeen digits. Which one the server takes follows from its own powers of ten, and an edit compares these texts to see whether somebody else was faster.

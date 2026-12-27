# CONVEX-25 Tables go out of Convex into every other database and back

**Steps.**

1. Copy the tables customers, orders, loose and everything out of Convex into PostgreSQL, MySQL, ClickHouse, SQLite and SQL Server. They have fields that only a few documents have, nulls, int64 values up to the largest one, bytes, dates, lists in lists, numbers such as `1e300`, `NaN` and `-0`, texts that look like numbers and lists, a text with a zero byte, and the fields `Name` and `name` beside each other.
2. Copy each of them back into a new table of Convex and compare every document.
3. Copy each of them from Convex into another table of Convex.
4. Copy four tables that link to each other as a whole into PostgreSQL, MySQL and SQLite.
5. Copy a shop with 9,000 sales out of SQLite into Convex as a whole, and then do it again.
6. Do the same in the window with **Copy to a database** and **Copy tables**.

**Expected.**

- Every document arrives, and a field that only one document has gets its column. The time a document was made is a date in the other database, down to the millionth of a second.
- What a database cannot keep, such as `NaN` in MySQL, is named with its row, its field and the reason. Everything else goes in when that was allowed, and nothing goes in otherwise.
- What comes back is what left. Numbers are numbers, texts are texts, also `5` and `[1]`, and bytes are bytes. An int64 comes back as one, and from SQLite it does when a number would round one of the values.
- From Convex into Convex nothing changes at all, and an int64 stays one inside of lists and objects too.
- Links and indexes come along into the other databases. On the way into Convex the program says that they belong into `convex/schema.ts`.
- Before a second copy of the same shop the program says that the tables are there already and that its rows are added to the ones in them, also those that are the same. Convex has no keys that could tell them apart.

**Why it exists.** A copy that rounds a number, or turns a text into a list, is found months later. The first run of this check found `1e300` cut to `1e62`, int64 fields that became numbers, and texts that became lists.

**Checked by.** `tools/convex.py cross` and the unit test CONVEX-25 in `app/crossing.blood`

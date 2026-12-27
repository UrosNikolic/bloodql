# CONVEX-23 Tables of Convex saved to files and brought back

**Steps.**
1. Save a table with a schema, one without, and one with every kind of value as JSON, JSON lines and SQL, both straight from the database and from the rows in the window.
2. Bring each file into a new table and compare the documents as Convex sends them.
3. Save the same tables as CSV, Markdown, Excel and Parquet.
4. Put a field that no document has yet into a table without a schema, with `insert`, with `update`, and with several statements together. Then the same with a name that begins with `_`, and in a table with a schema.
5. Save a table in which one document of 9,000 has a field that the others do not.
6. Write `int64(9007199254740993)`, `json('"5"')` and 9007199254740993 into a field that holds anything.

**Expected.**
- Every document is the same as before. A field that was missing is still missing, a null is a null, and a text such as `5`, `true` or `[1]` is still a text. So are `NaN`, `-0`, bytes, and texts with a zero byte.
- An int64 where nothing else can be is written as plain digits. Beside other numbers it is `{"$integer":…}` in JSON and `int64(…)` in SQL.
- Fields that only differ in capitals keep their names in JSON.
- A new field is there after the statement. Asked first or refused, no column stays behind. A misspelled name in a condition is still a mistake.
- The rare field is in the file.
- A number that JavaScript would round is refused, and the message says how to keep it.

**Why it exists.** A table was written with null where a field was missing and with texts where numbers were, and a field that only turned up on the way was left out without a word.

**Checked by.** `tools/convex.py saved`

# TRINO-16 Rows saved as SQL go back in as the same rows

**Steps.** On Trino, save rows with every kind of value as SQL, among them lists of bytes, of JSON and of rows, quotes, line ends and the smallest whole number. Run the file on an empty table with the same columns. Do it with 4,000 long rows. Run a file with a function that has a body of several statements, and one with a mistake in the middle.

**Expected.** The rows are the same. No statement is longer than the million letters the server takes. The function stays one statement, in a file and in the editor. After a mistake the app says how many statements stay and which line was wrong.

**Why it exists.** Trino turns no text into a date by itself, JSON into no date inside of a list, and a list of bytes would keep the letters that stand for them.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.

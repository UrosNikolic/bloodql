# TRINO-34 Rows of Trino are edited, copied and deleted in the window

**Steps.** Open a table of Iceberg with lists, days, numbers, empty values and NaN. Change cells of two rows and save them together. Change one of two rows that look the same. Copy a row, delete another one and save. Add a row, fill in nothing and save, also on ClickHouse. Hide a column as personal data and try to edit. Run a query and try to edit its answer.

**Expected.** Both edits arrive with one Save. Of the two equal rows neither changes, and the message calls the row by its first two values. The copy has every value of its row. An empty new row is not sent, and the window says to fill in a value. The SQL in the review finds the same row as Save does. While a value is hidden the window asks to show personal data first, and new rows can still be added. An answer says to open the table in Data.

**Why it exists.** The window asked for a key, which Trino does not have, so no row could be edited by hand although saving worked. The second of two edits was always refused, since the rows of the first one still counted.

**Checked by.** `app/trino_hand_tests.blood`, against the server `tr484` of the lab. Answers of queries by hand.

# FOLLOW-04 A link of several columns leads to the one row that all of them mean

**Steps.** Open a table whose foreign key has two columns, such as the number of an order and the number of a line. Follow the link from either of them, in a row that has both and in one where one is empty. Do it on every engine. In SQLite, also with a key that does not name the columns it points at. Edit the second of the two and look at the list of rows it offers.

**Expected.** Exactly one row shows, and the filter names both columns. Where one is empty a message says that the link leads to no row. The list offers each value once, and only those that go with the first column.

**Why it exists.** Only the column under the pointer was used, so line 1 of an order led to line 1 of every order.

**Checked by.** `app/follow_tests.blood`, `app/ops_tests.blood`

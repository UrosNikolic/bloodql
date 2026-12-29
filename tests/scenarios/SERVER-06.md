# SERVER-06 The window says that something stopped only once it did

**Steps.** On the Server page stop a statement that runs, one that has ended in the meantime, and one as a user who may not stop anything, such as a user of Trino whose access rules leave out `kill_query`.

**Expected.** The first says that it stopped, the second that it had ended already, and the third who can allow it. Nothing is said before the server answered. An agent hears the same words.

**Why it exists.** The window said that a statement was stopped and took it back when the server refused.

**Checked by.** `app/ops_tests.blood`

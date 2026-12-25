# RIGHTS-02 Opening a table somebody may not read

**Steps.** Connect as a user without rights and open a table in a closed schema. Copy the grant, run it as the owner, and press Try again.

**Expected.** Instead of rows there is a lock, a title that says you may not read this table, what the server said, and a button that copies the grant. Once it was run the rows are there. Tables that may be read are not affected.

**Checked by.** `app/denied_tests.blood`

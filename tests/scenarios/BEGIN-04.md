# BEGIN-04 An idle connection closes and comes back

**Steps.** Let a connection rest longer than its limit, with and without an open transaction.

**Expected.** It is gone from the server, and the next question opens it again with everything that runs after connecting. One with an open transaction stays.

**Why it exists.** Servers have few places.

**Checked by.** `app/begin_tests.blood`

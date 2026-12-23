# CONN-02 A closed connection comes back by itself

**Steps.** Close the session from the server, then read again.

**Expected.** The read just works.

**Why it exists.** Servers and networks drop idle connections.

**Checked by.** `app/db_tests.blood`

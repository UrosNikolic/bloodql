# NET-10 A certificate file that is not there

**Steps.** Give a connection a CA certificate that has been moved or deleted, with a full check. Test it. Do the same with the client certificate. Do it on Postgres, MySQL and ClickHouse.

**Expected.** The test says which file is not on this computer, and stops at Encryption. The password was not sent. A CA certificate that is not used, because nothing is checked, does not stand in the way.

**Why it exists.** Postgres answered with three lines about settings nobody has, and went on without the client certificate as if none had been chosen.

**Checked by.** `app/ways_tests.blood`

# PEOPLE-02 A password is sealed before it leaves

**Steps.** Make a user in PostgreSQL and ClickHouse, and read the statement that the server saw.

**Expected.** The statement has the sealed form and never the password itself.

**Checked by.** app/people.blood and app/ops_tests.blood

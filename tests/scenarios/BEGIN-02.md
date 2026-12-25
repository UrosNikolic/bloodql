# BEGIN-02 A mistake in it says so

**Steps.** Run nonsense, a new table on a connection that only reads, and a lone `begin`.

**Expected.** The connection does not open and says that what runs after connecting did not work, and why. Nothing was changed.

**Why it exists.** It must never be a way around read only.

**Checked by.** `app/begin_tests.blood`

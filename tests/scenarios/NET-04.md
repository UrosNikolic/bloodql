# NET-04 The secrets of the way there come from the keyring

**Steps.** Save the password of a proxy in the keyring and connect. Keep one for this run only, connect, then empty it and connect again.

**Expected.** The first two work. The last one says that the password is wrong.

**Checked by.** `app/ways_tests.blood` through `tools/private.py ways`

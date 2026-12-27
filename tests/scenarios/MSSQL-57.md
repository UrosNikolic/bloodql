# MSSQL-57 A server that never ends its answer while signing in

**Steps.** Connect to a server that takes the sign-in and then sends one small message after another without an end.

**Expected.** BloodQL leaves it after about twenty seconds and says so.

**Why it exists.** Every small message started the wait again, so the window would have waited for good.

**Checked by.** `tools/signs_in.py`

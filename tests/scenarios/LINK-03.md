# LINK-03 A name cannot add settings

**Steps.** Use a database name with quotes and host= in it.

**Expected.** It stays a name.

**Why it exists.** It could send the password to another server.

**Checked by.** `app/connection.blood`

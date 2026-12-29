# TRINO-33 A wrong name in another catalog is marked

**Steps.** On Trino, misspell a catalog, a schema, a table and a column of another catalog, each in a query of its own. Then read a hidden table such as `"orders$snapshots"`, and a schema that this user may not see.

**Expected.** Each wrong name gets a line under it, with the nearest right one as the fix. Hidden tables and what the server does not tell are left alone.

**Why it exists.** Names of another catalog were compared with those of the open one.

**Checked by.** `app/complete_abroad.blood`

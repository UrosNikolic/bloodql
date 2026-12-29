# SPACE-09 A catalog says what it keeps its tables in

**Steps.** Open Catalogs on a Trino server with several kinds of catalogs, one of which cannot be reached.

**Expected.** Each one has the name of its database as everybody writes it. The one in use says so, and the broken one says that it cannot be reached.

**Checked by.** `app/space_trino.blood`.

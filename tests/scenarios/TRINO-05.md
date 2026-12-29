# TRINO-05 A materialized view is listed once

**Steps.** Open a catalog of Trino that has tables, views and materialized views in several schemas.

**Expected.** Every schema lists its tables, then its views and materialized views. None of them is also listed as a table. When the server keeps its own lists from this user, everything else is still there.

**Checked by.** `app/objects_trino.blood`.

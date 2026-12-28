# MSSQL-06 SQL Server foreign keys in a schema comparison

**Steps.** Compare schemas with a different delete action and a missing unique index. On a disposable SQL Server, apply a comparison that adds a filtered index and a cascade. Compare again, then delete the parent row.

**Expected.** Drop the old constraint, add the index and recreate the constraint in one transaction. The second comparison has no changes. The child row survives the comparison and disappears when its parent is deleted.

**Checked by.** `app/sqlserver_catalog_tests.blood` and `app/sqlserver_tests.blood`

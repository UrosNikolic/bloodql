# TRINO-20 A lake says how large its tables are, and can be looked after

**Steps.** Open Space on an Iceberg catalog with a table that got its rows in several goes and lost some again, one with a space in its name, a view and a materialized view. Open a table, look at its partitions, and run every action. Take a table away from outside and read the page again. Open Catalogs, and open another one. Do it on a catalog that keeps no sizes, such as Hive.

**Expected.** Size, rows, files, deleted rows and the last change are right, and partitions by year and month are written as people write them. A table that cannot be read does not hide the others. Every action works and says what came of it, and what deletes something asks first. Without sizes the page is called Catalogs and only has those.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab, and `app/space_trino.blood`.

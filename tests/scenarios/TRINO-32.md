# TRINO-32 Another catalog is suggested name by name

**Steps.** Open one catalog of Trino and write a query. Type the beginning of another catalog, a point, a schema, a point, a table with a short name and that name with a point. Join tables of three catalogs in one statement. Refresh.

**Expected.** Behind `on` the whole condition comes first, such as `o.customer_id = c.id`, also when the two tables are in two catalogs. A condition that only the names suggest says so, and only a real key is called a foreign key. Each point brings what belongs there, which is the schemas, the tables and the columns of that catalog. A schema that the server keeps for itself comes last. Tables of the schema that the connection opened are written without it, all others with it. Only what a query names is read, once, and again after a refresh. No suggestion comes from a table of the same name in the open catalog. A name of two parts that begins with a catalog is not marked while it is typed, and afterwards the mark says what is missing.

**Why it exists.** Nothing was suggested beyond the open catalog, and joining catalogs is what Trino is for. Behind `shop.public.customers c` the columns of the open catalog's own customers were offered.

**Checked by.** `app/complete_abroad.blood`, `app/abroad_tests.blood`

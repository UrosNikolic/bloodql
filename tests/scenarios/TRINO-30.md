# TRINO-30 Trino works for somebody who may not read its system catalog

**Steps.** Give a user a rule that closes the catalog called system, as the documentation of Trino shows it. Connect as that user to an Iceberg catalog with a table, a view and a materialized view. Open each of them and its Structure, the diagram, Server with Space, Catalogs and Costliest statements, and rename the table. Then ask an agent for the same.

**Expected.** Tables, columns, sizes, the diagram and the names of all catalogs are there. The catalogs come without the column that says what they are kept in, and the one in use is marked. The materialized view is called one as soon as its Structure is opened, shows its script and offers what a view offers. Costliest statements and Running now say that this user may not see it and who can change that. Renaming says that materialized views could not be looked through, and still names the views.

**Why it exists.** Everything about columns came from the system catalog, so with such a rule no table had any.

**Checked by.** `app/trino_tests.blood`, and the window by hand

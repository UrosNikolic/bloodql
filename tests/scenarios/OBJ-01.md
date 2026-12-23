# OBJ-01 Everything in Postgres

**Steps.** Open the lab database `objects`, which has four schemas and one of every kind of thing, on Postgres 14 to 19. Look inside each one.

**Expected.** Empty schemas are listed too. Tables, partitions, foreign tables, views, materialized views, functions, procedures, aggregates, sequences, types, operators, collations, text search, extensions, foreign servers, publications, event triggers and roles all show, each with its script. A table shows its columns, keys, checks, indexes, triggers, rules, row policies, partitions, access and storage.

**Checked by.** `app/catalog_tests.blood`

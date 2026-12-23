# MAP-04 Awkward links in SQLite

**Steps.** A column with two links, one link over two columns, a link without a named target, and one to a table that is gone.

**Expected.** Five links are read, and the lost one is left out.

**Checked by.** `app/catalog_tests.blood`

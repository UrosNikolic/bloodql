# TOLD-02 Every server is heard while it works

**Steps.** Run a block that raises a notice every fifth of a second on the oldest and newest PostgreSQL, a cast that warns on every MySQL, and a slow read on both ClickHouse versions.

**Expected.** The first notices arrive long before the block ends, the warning belongs to the right statement, and ClickHouse tells how many rows it read. An error late in ClickHouse is still an error.

**Why it exists.** The library was told to ignore all of it.

**Checked by.** `app/remarks.blood`

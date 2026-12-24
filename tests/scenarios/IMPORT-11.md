# IMPORT-11 Stopping an import leaves no table behind

**Steps.** Start an import of four million rows into a new table and stop it from its card.

**Expected.** The card says Stopping and goes. No table and no open transaction are left.

**Why it exists.** The check looks at the end, since a table that is still being filled cannot be seen from outside.

**Checked by.** `bin/measure`

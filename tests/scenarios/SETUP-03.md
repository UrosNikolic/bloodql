# SETUP-03 A patch that no longer fits is named

**Steps.** Change a line inside a file in `patches/` so it cannot apply, and run `bin/setup`.

**Expected.** Setup stops, names the patch and the Blood version, and leaves the working copy as it was.

**Why it exists.** Upgrading Blood must not silently drop one of our fixes.

**Checked by.** `bin/regression`

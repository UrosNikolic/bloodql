# MSSQL-56 A value that a column cannot keep is refused and never changed

**Steps.** Import numbers with an exponent into decimals, numbers with too many digits, texts and bytes at the longest length and one more, letters outside the basic plane, and a GUID in braces.

**Expected.** What fits is stored exactly. What does not fit is refused with a sentence that says why, and the table keeps nothing of it.

**Why it exists.** `1e20` in a file became 6320 in a column of the type decimal(38, 0).

**Checked by.** `tools/in_order.py`

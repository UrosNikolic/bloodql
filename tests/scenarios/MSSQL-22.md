# MSSQL-22 The filter above the rows speaks SQL Server

**Steps.** On SQL Server type into the filter. Ask what fits for a name with a space, a `bit`, a day, an `ntext` and an `xml` column. Type a value halfway with `'` and with `N'`. Then do it in the window and press Enter.

**Expected.** Names come in brackets. A `bit` is 1 or 0 and today is `cast(getdate() as date)`. Nothing is offered that SQL Server refuses for the type. A value of a `varchar` column comes without N, so its index is used.

**Why it exists.** The suggestions knew the other databases only, and would have written filters that end in an error.

**Checked by.** `app/complete.blood`

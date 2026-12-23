# DDL-01 Reading an odd table script

**Steps.** Read a script with comments, quoted names holding commas and brackets, defaults, checks and table rules. Read broken and empty ones too.

**Expected.** Every column is found by its name, rules are not taken for columns, and a broken script gives nothing.

**Checked by.** `app/ddl.blood`

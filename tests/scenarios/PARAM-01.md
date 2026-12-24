# PARAM-01 Names are found where they are names

**Steps.** Read queries that hold `:name`, casts such as `::int`, times inside quotes, comments and the braces of ClickHouse.

**Expected.** Only real names become fields. A cast, a quoted time and a comment never do.

**Checked by.** `app/params.blood`

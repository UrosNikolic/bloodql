# PLAN-01 Tables are read from SQL as people and databases write it

**Steps.** Open files with comments, texts with semicolons in them, enums, keys at the end or beside a column, links added later, backticks and engines. Open files that break off anywhere.

**Expected.** Every table, column, key, default and link is read, and nothing that only stands in a text or a comment. A file that breaks off never stops the app.

**Checked by.** `app/plan_sql.blood`

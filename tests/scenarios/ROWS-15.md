# ROWS-15 A new row says what each cell will hold

**Steps.** Add a row to a table with a numbered key, a column with a default, a computed one, one that may be empty and one that may not. Do it on every engine, and with a type that brings its own default on PostgreSQL.

**Expected.** Before anything is typed the cells say default, computed, null and needed. In ClickHouse all say default, since every type has a value of its own there.

**Why it exists.** All of them said default, also where the column has none and saving fails without a value.

**Checked by.** `app/ops_tests.blood`

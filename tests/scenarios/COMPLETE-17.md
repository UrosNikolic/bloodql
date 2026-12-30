# COMPLETE-17 What gives rows without being a table keeps its other name

**Steps.** Write a short name behind a file on DuckDB, behind a function that gives rows, and behind a query in brackets. Press Enter right after it.

**Expected.** The name stays as it is and a new line begins. The names are offered where columns stand.

**Why it exists.** Enter behind `from 'suppliers.csv' s` turned the `s` into `sum(`.

**Checked by.** `app/complete.blood`

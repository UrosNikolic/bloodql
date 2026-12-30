# CHECK-06 A file that DuckDB reads is no mistake, and neither is its other name

**Steps.** On DuckDB write a query from a CSV file with a short name behind its path, and use that name in front of columns. Do the same with a file in double quotes, with `read_csv` and with a query in brackets.

**Expected.** None of these names is underlined. A column that a real table beside them does not have still is.

**Why it exists.** Every `s.` was underlined in `from 'suppliers.csv' s`, although the query ran.

**Checked by.** `app/check_tests.blood`

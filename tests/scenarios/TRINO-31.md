# TRINO-31 A function around a column that makes Trino read everything is named

**Steps.** On a partitioned table of a lake with more than a million rows, explain and then measure filters such as `date_format(day, '%Y-%m') = '1995-03'`, `month(day) = 3`, `lower(state) = 'o'` and `cast(day as varchar) like '1995-03%'`. Do the same with `year(day) = 1995`, `date_trunc('month', day) = date '1995-03-01'` and two plain dates.

**Expected.** For the first ones the plan says, before and after running, that all rows are read, which function stands in the way and what to compare instead. For the others it says nothing of that kind, because Trino makes dates out of them by itself and skips the files.

**Checked by.** `app/trino_tests.blood`

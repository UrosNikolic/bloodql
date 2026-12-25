# VIGIL-01 New rows are put first by what grows with them

**Steps.** Ask which column a watched table is ordered by, for a table with a counting key, one with a random key and times, one with a key of two columns, one with a text key, and one of ClickHouse with only times.

**Expected.** A counting key comes first, then the time a row was made. Where nothing grows with new rows, no column is claimed.

**Checked by.** `blood test app/vigil.blood`

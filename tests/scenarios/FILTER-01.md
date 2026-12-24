# FILTER-01 what is chosen becomes SQL, and that SQL the same choices

**Steps.** Take every condition that is offered for text, numbers, days, times, true and false, hidden and other columns, on all four engines, with quotes, percent signs, backslashes, commas and other alphabets in the value. Write each as SQL and read that SQL back.

**Expected.** The same choices come back every time. A list is taken apart at its commas, except inside double quotes.

**Checked by.** `app/where_tests.blood`

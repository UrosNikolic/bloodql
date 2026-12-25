# ALL-10 Ten million rows

**Steps.** Open a table of 10 million rows, sorted by its key, by time downwards and by an amount. Go to row 2,000,001, five pages on from there, and to the last page.

**Expected.** The right rows every time. Each of the five pages and the last one are here within 60 ms.

**Checked by.** `app/pages_speed_tests.blood`

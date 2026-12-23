# BOARD-24 A metric is written once, and changing it changes every query

**Steps.** Write metrics that use each other into queries, beside texts, comments, arrays and parameters of ClickHouse. Then a metric that uses itself, one that is there twice and an empty one.

**Expected.** Only the metric's name in { } is replaced, always in brackets. The three mistakes are said in words before anything is asked.

**Why it exists.** Two tiles that work out revenue in two ways are worse than none.

**Checked by.** `app/metrics.blood`

# PAGE-02 Every page from both ends

**Steps.** Open a table of 1,050 rows in PostgreSQL, MySQL and ClickHouse, sorted by its key, by a column with many equal values, by two columns in different directions and by one with empty values. Go three pages on, one back, to the end, back from there to the start, to row 1,042 and to a row that does not exist. Read the page again in between.

**Expected.** Every page has exactly the rows that stand there in one long list. Nothing is missing or there twice where one page ends and the next begins. A row behind the end leads to the end. A table without a key goes to its end as well.

**Checked by.** `app/pages_tests.blood`

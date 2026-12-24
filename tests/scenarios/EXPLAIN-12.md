# EXPLAIN-12 A step is explained with its own table and index

**Steps.** Look at the words for a scan, an index scan and joins that keep or drop rows without a partner.

**Expected.** The sentence names the table and the index of that step. A step nobody knows yet gets no sentence.

**Checked by.** `app/steps_tests.blood`

# EXPLAIN-14 Details are told in words and sizes that a person knows

**Steps.** Open a step with buffers, sorting, memory and rows that were dropped.

**Expected.** Pages come with their size in MB, memory is in MB, numbers are grouped, and the names are plain words. A detail nobody knows yet stays as the database said it.

**Checked by.** `app/steps.blood`

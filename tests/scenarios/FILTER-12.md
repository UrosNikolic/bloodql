# FILTER-12 a hidden column is never asked about

**Steps.** On a connection that hides personal data, open the conditions, and the menu of a column that is hidden.

**Expected.** The hidden column is not among the ones to choose from. Its menu offers to show personal data and to copy the name, and no order or filter.

**Why it exists.** Any answer about a hidden value gives some of it away, and the server refuses it, so offering it only led to an error.

**Checked by.** `app/sifting.blood`

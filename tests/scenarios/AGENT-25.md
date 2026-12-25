# AGENT-25 An agent keeps a filter for a table

**Steps.** Let an agent keep a filter for a table, ask which ones are kept, keep the same one again, try one with a column that is not there and one that ends its bracket to add another statement, and take the first away.

**Expected.** Only a condition that the database accepts is kept, and the person can choose it from the menu of the filter. Nothing is kept twice. The others are refused with the reason, and nothing changes in the database.

**Checked by.** `app/agents.blood`

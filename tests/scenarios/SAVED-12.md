# SAVED-12 The query list names the whole table

**Steps.** Write queries that read `[Legacy CRM].[Customer Master (DO NOT USE)]`, a name with quotes, dots or brackets in it, a function and a query inside of brackets. Look at the list on the left.

**Expected.** Beside the query stands the whole name of the first table, without its quotes.

**Why it exists.** The list said `[Legacy` and `messy.Customer`.

**Checked by.** `app/menu.blood`

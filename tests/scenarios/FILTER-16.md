# FILTER-16 A filter asks whether a field of a document is missing

**Steps.** On Convex, open the filter above a table, choose a field that not every document has, and open the choices. Take is missing, then is there. Close the filter and open it again. Do the same with a field that every document has.

**Expected.** Both choices stand at the end of the list, and the rows are the ones without the field, then all others. The filter opens again with the same choice. A field that is always there has neither of them.

**Checked by.** `app/where.blood`

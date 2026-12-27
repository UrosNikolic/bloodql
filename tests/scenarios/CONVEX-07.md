# CONVEX-07 A missing field can be asked for anywhere in a statement

**Steps.** On Convex, count the documents of a table where a field is missing. Ask with `is unset()`, `is not unset()`, `= unset()`, `<> unset()`, `is distinct from unset()`, with `not` in front, inside `or`, inside `case`, inside `sum(…)`, in a join, in the list of columns, and on `shown(field)`. Then write `unset() = city`, `city in ('Oslo', unset())` and `case city when unset() then 1 end`. Then set a field to `unset()`, with and without a `where` that asks for a missing field.

**Expected.** Every form gives the same count, and the two halves add up to all documents. The three that cannot be answered are refused, and the hint says to put the field first. Setting a field to `unset()` removes it. A text or a comment that contains `is unset()` stays as it is.

**Why it exists.** `is not unset()` gave every document, because SQLite only sees null for a field that is not there.

**Checked by.** `tools/convex.py`

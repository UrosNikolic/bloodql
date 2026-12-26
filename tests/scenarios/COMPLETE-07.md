# COMPLETE-07 the filter knows what fits where the caret is

**Steps.** Ask for suggestions at many places of a condition. At the start, after a column, after `=`, inside quotes, after `and`, after a bracket, and inside something that is more than a condition.

**Expected.** A column where a name belongs, a comparison that fits its type after it, values after that, and `and` or `or` once a condition is whole. Names that need quotes get them. Nothing comes where the filter cannot tell.

**Why it exists.** The editor suggested as you type, and the filter above the rows did not.

**Checked by.** `app/complete.blood`

# CONVEX-49 Only rows with this value, in a field that holds everything

**Steps.** Open a table of Convex with a field of type `any` or a union, with `5`, `5n`, the text "5", the text "null", `true`, the text "true", bytes, a list and an object. Choose Only rows with this value on each of them, then Hide rows with this value.

**Expected.** Each time the rows with that value are found, and a text that looks like a number, a list or `true` is not mistaken for one. `5` and `5n` are the same number. Hide rows with this value leaves those out and keeps the rows without the field.

**Why it exists.** The quotes that tell the text "5" from the number 5 went into the filter, which then found nothing.

**Checked by.** `app/menu.blood`, `tools/convex.py` and by hand

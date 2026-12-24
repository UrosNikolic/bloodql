# EXPLAIN-13 Conditions are written the way a person would

**Steps.** Read conditions with brackets around every part and a type behind every value.

**Expected.** `((total > '940'::numeric) AND (status = 'open'::text))` reads `total > 940 AND status = 'open'`. Brackets that matter stay, and so does everything inside a text.

**Checked by.** `app/steps.blood`

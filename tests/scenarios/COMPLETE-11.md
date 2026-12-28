# COMPLETE-11 Fields inside an object, the words of a field and unset on Convex

**Steps.** In SQL on Convex, type `address ->> '`, a chain of two, `status = `, `status in (`, and `status is `. Then type `int`, `mom`, `uns`, `sho` and `mat` where a value or a condition goes.

**Expected.** The fields of the object, the words that the schema allows, and null and unset() are offered. `int64(`, `moment(`, `unset()`, `shown(` and `match` come with a few words about what they do. Everywhere else the usual words come.

**Checked by.** `app/complete_convex.blood`

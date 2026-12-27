# COMPLETE-11 Fields inside an object, the words of a field and unset on Convex

**Steps.** In SQL on Convex, type `address ->> '`, a chain of two, `status = `, `status in (`, and `status is `.

**Expected.** The fields of the object, the words that the schema allows, and null and unset() are offered. Everywhere else the usual words come.

**Checked by.** `app/complete_convex.blood`

# CONVEX-05 A field that is missing and one that is null are two different things

**Steps.** Set a missing field to null, remove a field that is null, and remove one that has a value. Set each back.

**Expected.** A missing field shows as unset and a null as null. Each change is saved as what it is, a change by somebody else in between is noticed, and setting a value back leaves nothing to save.

**Why it exists.** Both showed as null, and a document is not the same with one or the other.

**Checked by.** `app/documents.blood`

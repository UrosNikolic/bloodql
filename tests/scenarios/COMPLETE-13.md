# COMPLETE-13 A statement for Convex can begin with call or with ctx

**Steps.** On Convex, write `c` at the beginning of a statement, then `ct`, then the same behind a statement that is there already.

**Expected.** `call` and `ctx.db.query` stand on top. Behind another statement only `call` is offered, since a script holds the whole text.

**Checked by.** `app/complete_script.blood`

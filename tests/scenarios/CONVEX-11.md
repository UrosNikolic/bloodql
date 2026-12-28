# CONVEX-11 A function runs as a user

**Steps.** Run `call shop:whoami({}) as 'ann'`, then with `as { subject: "ann", name: "Ann" }`, with a value to fill in, and then without `as`. Leave the user empty.

**Expected.** The function sees that user, and the next call sees nobody again. Without the id of a user the call is refused with an example.

**Checked by.** `tools/convex.py`

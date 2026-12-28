# SAVED-13 A password that a statement sets never reaches the history

**Steps.** Run `alter user … password`, `create user … identified by`, `set password`, `alter login … with password` and `create user mapping … options (password …)`, then look at the history.

**Expected.** Each statement is there with `<left out>` in place of the password. A normal question about a column called password is kept as it is.

**Why it exists.** The history is a plain file, and secrets belong in the keyring.

**Checked by.** `app/library.blood`

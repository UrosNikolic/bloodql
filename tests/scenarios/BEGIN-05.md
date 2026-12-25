# BEGIN-05 A command gives the password

**Steps.** Set a command. Open two sessions. Let the password it gave run out.

**Expected.** It is asked once for all sessions, and once more when the server no longer takes what it gave. Nothing of it is written down.

**Why it exists.** 1Password, Vault and cloud tokens.

**Checked by.** `app/begin_tests.blood`

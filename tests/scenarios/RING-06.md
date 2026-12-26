# RING-06 A password that cannot be saved is no riddle

**Steps.** On a computer without `secret-tool`, add a database by its link with a password. Do the same where the keyring refuses.

**Expected.** The database opens both times. The first time it says that passwords and keys are only kept until BloodQL closes, because secret-tool is not installed, and one click copies the command that installs it. The second time it says that the keyring did not take it. It is said once each time the app runs.

**Why it exists.** Ubuntu comes without `secret-tool`. The app asked for the password again after every start and never said why.

**Checked by.** `tools/measure.py`

# NET-07 A tunnel ends with everything it started

**Steps.** Make tunnels with a command that starts another program to do the work, then end the app.

**Expected.** Three seconds later none of these programs runs.

**Why it exists.** The AWS command line starts a second program that would go on listening.

**Checked by.** `tools/private.py ways`

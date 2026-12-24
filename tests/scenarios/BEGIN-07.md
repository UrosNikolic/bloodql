# BEGIN-07 Commands are never brought by a link or an agent

**Steps.** Open a link with such a setting in it. Let an agent set a command, and let one lead a saved connection to another server.

**Expected.** The link sets nothing. The agent is told that only a person can do it. The command stays behind when the connection goes elsewhere.

**Why it exists.** Whoever could set it would run programs on this computer, or get the password.

**Checked by.** `app/begin_tests.blood`

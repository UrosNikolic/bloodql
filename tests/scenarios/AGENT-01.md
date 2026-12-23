# AGENT-01 An agent adds a connection

**Steps.** With the window closed, let an agent prepare a connection. Open the window and let it try again. Type the password and save.

**Expected.** Closed, the agent is told that nobody can allow it. Open, the form is filled in and says who prepared it. After saving, the agent is told yes. It never gets the password.

**Checked by.** `tools/measure.py`

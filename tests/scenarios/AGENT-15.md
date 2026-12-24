# AGENT-15 An agent moves a connection to another server

**Steps.** Let an agent change the host and type the password again. Let it change the host once more and save without a password.

**Expected.** The form asks for the password, and what is typed is kept. Without it the old password is thrown away and never goes to the new address.

**Why it exists.** A misled agent could otherwise send a password to a server of somebody else.

**Checked by.** `tools/measure.py`, `setting_up_agents`

# AGENT-30 A connection changes while the person decides

**Steps.** Let an agent ask for a change, edit the connection so that it leads to another server, then allow the change.

**Expected.** Nothing is done on either server, and the agent hears that the connection was changed in the meantime.

**Why it exists.** A yes is for the database that was shown.

**Checked by.** `tools/holes.py`

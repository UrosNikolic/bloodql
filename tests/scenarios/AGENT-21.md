# AGENT-21 An agent stops what runs too long

**Steps.** Run a statement of a minute on the server from elsewhere. Let an agent find it with get_activity and stop it. Let it try the same again.

**Expected.** The window shows whose statement it is, what it runs and the SQL that stops it. After Allow once it ends. What has ended already is said, and nobody is asked. A connection that never changes, or where agents may only read, refuses.

**Checked by.** `an_agent_tidies` in `tools/measure.py`

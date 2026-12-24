# GATE-02 An agent works over HTTP

**Steps.** Send initialize, look at the tools and run a query. Send a message that wants no answer.

**Expected.** The same answers as through the pipe, 202 for what wants none, and the agent's name in the log.

**Checked by.** `tools/gate.py`

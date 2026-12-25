# AGENT-24 An agent runs what cannot be part of a transaction

**Steps.** On PostgreSQL, let an agent propose to create a database, to delete it, and to build an index concurrently, and allow each. Let it propose one of them together with another change.

**Expected.** Each one runs. Together with another change it is refused before anybody is asked, and the agent hears to propose it on its own.

**Why it exists.** All statements of a change run in one transaction, and PostgreSQL refuses these there.

**Checked by.** `app/agents.blood` and `an_agent_at_work` in `tools/measure.py`

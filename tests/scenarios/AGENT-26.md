# AGENT-26 An agent proposes how to read a column

**Steps.** On PostgreSQL keep an encrypted column. Let an agent propose a rule for it with `update_connection`. Look at the rule, type the key and save. Let the agent read the connection and the table, and propose a second rule that uses the same key.

**Expected.** The form opens where the rule is, with the reason of the agent. The person types the key, and the column reads at once. The agent hears that it was saved, gets the column as it is stored, and never the key. A rule that would use a value of the person again is refused.

**Checked by.** `tools/measure.py`, agent_rule, and `app/agents_more.blood`

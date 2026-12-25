# AGENT-18 The history and old versions for agents

**Steps.** Let an agent list the history while one connection is closed to agents, search in it, list the earlier versions of a query and read one of them. Ask it to delete, rename and remove while no window is open, and with names that do not exist.

**Expected.** Nothing of a connection that is closed to agents is in the answer, and nothing of one that is gone. Without a window nobody can allow anything, so nothing changes. Every refusal says what to do instead.

**Checked by.** `app/agents_saved.blood`

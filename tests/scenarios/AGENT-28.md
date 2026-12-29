# AGENT-28 What an agent sets never lasts, and its change lands where the person saw it

**Steps.** As an agent, send `set`, `reset` and `use` to every kind of server. Call `set_config` in a question, then ask where a table is. With two tables of one name in two schemas, propose a change to one of them after such a question, and allow it.

**Expected.** The settings are refused with a reason. The next question runs as if nothing had been set. The approved change runs in a session of its own and reaches the table that the request showed.

**Why it exists.** A setting that stayed could have led an approved change to another table of the same name.

**Checked by.** `tools/holes.py`

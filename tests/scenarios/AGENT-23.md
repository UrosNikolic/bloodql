# AGENT-23 An agent asks what changed since a day

**Steps.** Let an agent call compare_schemas with since and a day. Do it with a day before the first version, with something that is no day, and without since and with.

**Expected.** It hears which tables are new, gone and changed since then, and how. When there is no version from that day, it hears from which day on there is one.

**Checked by.** `app/agents.blood` and `comparing_in_the_diagram` in `tools/measure.py`

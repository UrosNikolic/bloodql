# AGENT-04 A person allows a change, or does not

**Steps.** Let an agent propose two statements. Deny them, then allow them. Propose a delete that says the wrong number of rows, and allow it.

**Expected.** Denied, nothing changes. Allowed, both statements run together. With another number of rows than was shown, nothing changes.

**Checked by.** `tools/measure.py`

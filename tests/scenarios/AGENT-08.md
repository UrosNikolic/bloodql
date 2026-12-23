# AGENT-08 An agent compares two schemas

**Steps.** Call compare_schemas without saying which schemas, with the same one twice, and with two that differ.

**Expected.** The first two say what is missing. The third lists every difference and the SQL, and changes nothing.

**Why it exists.** Everything a person can do has a tool that uses the same code.

**Checked by.** `tools/measure.py`

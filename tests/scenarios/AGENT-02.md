# AGENT-02 What an agent may do with a connection

**Steps.** Try to read through a connection that was just added. Allow reading, then read and try to change something in both ways.

**Expected.** New connections are closed to agents. With reading allowed, rows come back and the database itself refuses a change.

**Checked by.** `tools/measure.py`

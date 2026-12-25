# AGENT-16 An agent plans a schema

**Steps.** Let an agent call plan_schema with DBML, with SQL and with a file, for each kind of database and in each format. Give it a mistake.

**Expected.** It gets SQL, DBML or Mermaid, or a file for the person. Nothing runs. A mistake names its line, and links that lead nowhere are told.

**Checked by.** `app/agents.blood`, `tools/planning.py`

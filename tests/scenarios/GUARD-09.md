# GUARD-09 An agent takes rows out

**Steps.** Export rows, a board, a table and a backup through an agent, on an open, a paranoid and a closed connection.

**Expected.** An open one lets them go. A paranoid one asks a person, or says that only a person can. One that is set to never refuses. What left is in the log with the name of the agent.

**Checked by.** `app/agents_guard_tests.blood`

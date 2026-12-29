# AGENT-31 An agent looks at files

**Steps.** As an agent, look at a file in a normal folder and at one in a hidden folder of your home, also through `..`. Let it import a file, and before you allow it put other rows of the same length and the same time into it. On a connection that hides personal data, ask for the history.

**Expected.** The agent hears the columns and types and no value. Hidden folders stay closed. The changed file is not imported. The history shows the statements without the texts in them.

**Why it exists.** A look at a file needs no approval, so it must not give away what is in it.

**Checked by.** `tools/holes.py`

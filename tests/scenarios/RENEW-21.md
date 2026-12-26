# RENEW-21 The two copies know which one they are

**Steps.** Ask for the finished one and the early one on Linux and on a Mac, by their folder. Add both to the settings of each agent.

**Expected.** `BloodQL Preview` and `BloodQL Preview.app` are the early one, and nothing else is. Agents get two entries, `bloodql` and `bloodql-preview`, and neither replaces the other.

**Why it exists.** Both copies are the same files, so only the name of the folder can tell them apart.

**Checked by.** `app/news.blood` and `app/setup.blood`

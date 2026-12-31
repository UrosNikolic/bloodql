# TALK-34 The assistant with a model of OpenCode Go

**Steps.** In the settings of the assistant choose Another, with an address at opencode.ai. Ask two questions in one talk, begin a new talk and ask again. Ask a model at another address.

**Expected.** Every question to opencode.ai carries `x-opencode-session`, the same one through a talk and another one in the next. No other server gets it.

**Why it exists.** OpenCode Go refuses a question without it.

**Checked by.** `app/asking_tests.blood`

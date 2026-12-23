# SSH-02 A failed tunnel says so

**Steps.** Use an SSH server that refuses, and one written as an ssh option.

**Expected.** Both are reported as SSH problems, and the option runs nothing.

**Why it exists.** A shared connection could otherwise run a command.

**Checked by.** `tools/private.py`

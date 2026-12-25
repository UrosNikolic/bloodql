# SSH-08 SSH servers on the way

**Steps.** Open a file on another computer through one and through two jump servers, through one that refuses, and through ones written as an ssh option or a command.

**Expected.** The first two open. The one that refuses is reported as an SSH problem, and the rest are refused before ssh starts.

**Why it exists.** Jump servers could only be set in `~/.ssh/config`, and those of DBeaver were lost on the way here.

**Checked by.** `tools/private.py far`

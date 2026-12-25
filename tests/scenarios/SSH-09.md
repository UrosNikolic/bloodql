# SSH-09 The agent of a connection

**Steps.** Sign in with a key that only one agent has, on the last server and on one on the way, with that agent, without it, and with a socket that is not there or not written as a path.

**Expected.** It opens only with that agent. A socket that is no whole path is refused with the reason.

**Why it exists.** Some people keep the keys of their work in an agent of its own.

**Checked by.** `tools/private.py far`

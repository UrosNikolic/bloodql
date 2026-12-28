# AGENT-27 Questions of agents and changed files arrive when the system has no watcher left

**Steps.** Let other programs hold every inotify watcher that Linux gives a person, open BloodQL, let an agent ask for a change, and change a theme, a format and a setting in their files. Do it again with watchers that run out only after the first folders.

**Expected.** Everything shows within a second or two. While nothing changes nothing is read again.

**Why it exists.** With 1,024 watchers in use by other programs the window never heard of a question or of a changed file, and said nothing about it.

**Checked by.** `tools/watchers.c` through `tools/regression.py`

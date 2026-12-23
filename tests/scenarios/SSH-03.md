# SSH-03 A tunnel never outlives the app

**Steps.** End a program while its SSH tunnels are open. Then start a program the way a tunnel is started and kill its owner without a warning.

**Expected.** Within three seconds nothing of either is left running.

**Why it exists.** A crash used to leave the way to a server open, and every test run left a tunnel behind.

**Checked by.** `tools/private.py`

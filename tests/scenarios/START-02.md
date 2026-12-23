# START-02 The first start is fast too

**Steps.** Push the app and its libraries out of memory, then open it. Ten times.

**Expected.** Even the slowest reaches its first picture within 100 ms (S1). Libraries that other programs are using stay in memory, so a start right after a reboot can take longer.

**Why it exists.** Above 100 ms a person notices the wait.

**Checked by.** `bin/measure`

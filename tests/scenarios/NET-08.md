# NET-08 A proxy is set up in the window, step by step

**Steps.** Open a connection to a name that only a proxy knows. Test it. Choose Proxy, fill it in and test. Then type its password, the name on the certificate and the password of the database, with a test after each. Save.

**Expected.** Every test gets one step further and says what is missing. The buttons never move. The tables open, and no password is in the file with the connections.

**Why it exists.** The result of a test used to push the form up, so the second click on Test hit nothing.

**Checked by.** `tools/measure.py`

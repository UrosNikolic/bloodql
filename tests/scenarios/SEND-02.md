# SEND-02 Rows never go to the wrong place

**Steps.** Call a webhook that redirects, one with a stranger's certificate, one without encryption on another computer, and one with line breaks in its address.

**Expected.** Nothing is sent to any of them. The address of a webhook is in no file and no message.

**Why it exists.** The address of a webhook works like a password.

**Checked by.** `tools/sending.py`

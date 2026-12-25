# SSH-10 A password goes to no other server

**Steps.** Type a passphrase for a jump server, close the connection and open it again. Do the same without a jump server.

**Expected.** With a jump server it is asked for again. Without one it is remembered.

**Why it exists.** The first server that asks used to get what was saved, and with a jump server that can be another one.

**Checked by.** `tools/private.py far`

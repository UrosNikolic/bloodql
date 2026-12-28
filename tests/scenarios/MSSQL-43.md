# MSSQL-43 A sign-in that is sent on to another server

**Steps.** Sign in to a pretend SQL Server that sends everybody on to another address, as Azure does with its default connection policy. Send on to a server under its right name, to one whose certificate is for another name, to one that only takes strict encryption, to itself, to a port where nobody listens, and to texts that are no address. Then end the session on the server and ask again

**Expected.**

- The question is answered by the other server.
- The full check looks at the certificate of both, and the name a person gave for the certificate counts only for the first.
- A server that sends on to itself is given up on after three times.
- A refusal names the other server and its port.
- What is no address leads to no connection at all.
- A new connection begins at the first address again.

**Why it exists.** BloodQL refused these servers and asked for another connection policy.

**Checked by.** `tools/sends_on.py`

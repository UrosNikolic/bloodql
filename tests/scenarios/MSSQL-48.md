# MSSQL-48 The Kerberos ticket of the computer signs in

**Steps.** Leave the user and the password empty. Connect without a ticket, then get one with `kinit` and connect again, once with the name of the server and once with its number. Connect to a server the directory does not know

**Expected.**

- With a ticket it signs in without asking for anything.
- Without one it names the server it wanted a ticket for, and how to get it.
- Nothing of Kerberos is loaded for any other connection.

**Checked by.** `tools/signs_in.py`, with a Kerberos server of its own on this computer

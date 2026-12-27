# MSSQL-49 An access token signs in

**Steps.** Leave the user empty and let a command print a token of Microsoft Entra. Do it with one that no longer holds, with a server that takes no tokens, and with a text that is no token

**Expected.**

- It signs in with the token, which is only sent to the server that is asked for.
- A refusal never repeats the token.
- A text that is no token is not sent, and it asks for the login.

**Checked by.** `tools/signs_in.py`

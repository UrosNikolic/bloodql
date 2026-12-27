# MSSQL-47 A Windows account signs in with its password

**Steps.** Give a user such as `CORP\ana` with its password. Do it with letters of other languages in both, with a server that signs its questions and with one that does not, with a wrong password, and with a server whose question is broken

**Expected.**

- It signs in, and the server gets a proof and never the password or its length.
- A wrong password is refused in the words of the server.
- What the server says about whom the proof is for is left out of it, so nobody in between can use it somewhere else.
- A broken question ends the sign-in with a sentence that says so.

**Checked by.** `tools/signs_in.py`, whose server works out the proof with code of its own and then hands over to a real SQL Server. It also compares the proof with the values that Microsoft publishes, and gives it half a million broken questions

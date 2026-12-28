# MSSQL-45 An instance is reached by its name

**Steps.** Give `localhost\SHOP` as the host and leave the port empty, with something on UDP port 1434 that answers the way SQL Server Browser does. Let the first question get lost. Ask for an instance that only has named pipes, for one nobody knows, and for ones with broken answers. Do it with nobody on that port, with a port beside the name, and through a proxy

**Expected.**

- It connects to the port that belongs to the name, and the certificate is checked against the name of the computer alone.
- A port that is entered counts more than the name.
- An instance that cannot be reached is refused with what to do about it, and within five seconds when there is no answer.
- Through a tunnel the port has to be entered, and that is what it says.

**Checked by.** `tools/sends_on.py`

# CONN-28 A connection is given to somebody else without its secrets

**Steps.** Set up a connection with a proxy, a command that gives the password, SQL of its own and rules with a key in one of them. Export it as a file, twice. Import the file.

**Expected.** The second file gets a name of its own. No password, key, command or home folder is in the file. What comes back reaches the same database in the same way with the same protection, and agents may do nothing.

**Checked by.** `app/sharing.blood`

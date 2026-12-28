# CONN-29 A file with connections comes from a stranger

**Steps.** Import a file whose connection has a command, SQL that runs by itself and rights for agents.

**Expected.** The commands and the rights are gone. All of the SQL can be read before anything is added, also a long one and one inside a rule for a column, and the connection is not ticked, while a plain one is. The assistant gets names at most.

**Why it exists.** A file that somebody sends must never run anything on this computer.

**Checked by.** `app/sharing.blood`

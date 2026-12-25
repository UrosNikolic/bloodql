# CONN-29 A file with connections comes from a stranger

**Steps.** Import a file whose connection has a command, SQL that runs by itself and rights for agents.

**Expected.** The commands and the rights are gone. The SQL is written under the name and the connection is not ticked, while a plain one is.

**Why it exists.** A file that somebody sends must never run anything on this computer.

**Checked by.** `app/sharing.blood`

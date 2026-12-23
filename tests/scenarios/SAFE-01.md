# SAFE-01 Read only cannot be talked out of it

**Steps.** On a read only session, delete, update, create, a writing WITH, switching the transaction or the session back to writing, COMMIT then BEGIN, COMMIT AND CHAIN, several statements in one text, and a DO block. Then try to write files, read files, start a program and reach another database from the server, with the names hidden in quotes, codes and comments.

**Expected.** Each one is refused and the rows are unchanged. What a read only transaction would let through is never sent, and no file appears on the server.

**Why it exists.** Switching the transaction back to writing once got through, and so did COMMIT AND CHAIN. A superuser can start programs with COPY TO PROGRAM inside a read only transaction.

**Checked by.** `app/db_tests.blood`

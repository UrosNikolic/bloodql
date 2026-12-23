# SAFE-01 Read only cannot be talked out of it

**Steps.** On a read only session, delete, update, create, a writing WITH, switching the transaction or the session back to writing, COMMIT then BEGIN, COMMIT AND CHAIN, several statements in one text, and a DO block.

**Expected.** Each one is refused by the server, and the rows are unchanged.

**Why it exists.** Switching the transaction back to writing once got through, and so did COMMIT AND CHAIN.

**Checked by.** `app/db_tests.blood`

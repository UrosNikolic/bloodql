# MSSQL-37 Broken answers of a SQL Server never end the app

**Steps.** Take answers that real servers gave for every type of column, errors, messages, several results, a sign-in and a plan, and the bytes of tree positions and shapes. Change them at random, for some with the frames around them and for some only what is inside, and read them with the code of the app, built to stop at the first byte read too far. Do so for half a minute, with six at a time.

**Expected.** Millions of them are read, and none ends the program, reads memory that is not its own, keeps memory, takes seconds, or asks for more memory than the answer can hold.

**Why it exists.** The answers come over a network from a computer that may be anybody's. This reader was written from the ground up.

**Checked by.** `tools/broken_replies.py`

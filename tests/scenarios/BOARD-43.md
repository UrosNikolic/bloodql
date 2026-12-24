# BOARD-43 a board without a connection shows where its tables are

**Steps.** Compare boards that name no connection with the tables of several databases.

**Expected.** A board is listed where at least half of its tables exist. Boards about PostgreSQL itself are listed on PostgreSQL only.

**Why it exists.** Boards made before a board could belong to a connection have no such line.

**Checked by.** `app/belonging.blood`

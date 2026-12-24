# MOVE-02 Indexes and links are written for the engine they go to

**Steps.** Plan two tables with an index of the same name in both, and a link over two columns, for each engine.

**Expected.** Names are written the way the engine wants them. PostgreSQL and SQLite get two different index names, MySQL keeps them, and ClickHouse gets none. A link only comes along when the table it points at does.

**Checked by.** `app/moving.blood`

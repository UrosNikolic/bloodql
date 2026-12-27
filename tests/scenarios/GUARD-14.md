# GUARD-14 Hidden columns of SQL Server cannot be reached around the check

**Steps.** As an agent, ask for a hidden column through a variable, a histogram, a saved plan, the query store, `for json`, a renamed column, a computed column, a full-width letter in its name, and behind a plan. On MySQL do it with `set @a = (select …)` and `desc analyze select …`.

**Expected.** Each is refused before it reaches the database. Statements beside them that say nothing of it run.

**Why it exists.** On MySQL the last two showed hidden values up to 0.9.17.

**Checked by.** `GUARD-14` in `app/hiding_tests.blood`

# MSSQL-40 A name has brackets when SQL Server wants them, and not otherwise

**Steps.** Type `ord` in a query on SQL Server and take the suggestion `orders`. Take one for a column called `order` and one for `two words`. Ask an agent for a table, open a filter and copy a statement.

**Expected.**

- `orders`, `OrderLines`, `name` and `date` stand as people write them.
- `[order]`, `[User]`, `[two words]` and `[1st]` have brackets.
- Every word that some database keeps for itself is taken by the server the way it is written, as a column and as the name of a table.
- What BloodQL sends by itself still has brackets everywhere.

**Why it exists.** Every name in a suggestion came with brackets, so a query of three words looked like something a machine had made.

**Checked by.** `app/sqlserver_tests.blood`

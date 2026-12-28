# Find out why a query is slow

`{explain}` shows how the database would run the query. `{measure}` runs it and shows where the time really went.

You get the reason in plain words first, such as rows that are read only to be thrown away, and the plan below it with the slowest part marked.

## Try the fix

On PostgreSQL, Try it builds the missing index, runs the query again, shows the new time and undoes the index right after. It is never offered on a production connection.

SQL Server names the index it misses before the query has run at all.

## Compare

Measure twice and both plans stand side by side, so you see what a change did.

## What is slow right now

Costliest statements under Server lists what takes the most time overall, for all programs that use the database.

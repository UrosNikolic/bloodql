# Work with MariaDB

Choose MariaDB when you add a database, or paste its address, such as `mariadb://ana@db.example.com/shop`. The link that the driver for Java takes works too. BloodQL asks the server what it is, so everything below is there even when the connection says MySQL.

Sign in with any password that MariaDB knows, from the oldest kind to `ed25519`, PARSEC and PAM. One that would go over the line in the open waits until the connection is encrypted.

## Tables that keep their history

The list calls them tables with history. Right-click one and choose See its history. Every version of its rows comes, the newest first. Below that query is one with the table as it was a day ago.

```
select *
from prices for system_time as of '2026-12-01 09:00:00'
```

You change such a table like any other. MariaDB wants to know what happens to the old rows when a column changes, and BloodQL tells it to keep them. Empty deletes the rows one by one, since such a table cannot be emptied at once, and the history stays.

## Rows

A vector is a list of numbers, such as `[0.12, -0.5, 1]`. You edit, copy and export it in that form. UUIDs and addresses show as they are, and JSON opens as a tree although MariaDB keeps it as text.

## Slow queries

Explain draws the plan, and measured it adds the rows and the time of every step. The advice above it only names what your version has. Where an index would help, BloodQL can build it, time the statement again and take the index away when it was no good.

**Study every column** under Size and maintenance reads a whole table and notes how its values are spread. MariaDB then plans better for columns that have no index, and it never does this on its own.

## Sequences and packages

They have groups of their own in the sidebar, with a script that makes them again. Comparing two databases knows them too, and so do backups.

## Backups

They are made with `mariadb-dump`, which comes with the MariaDB client. `mysqldump` leaves out sequences, packages and the rows of the past, so BloodQL does not use it here. From MariaDB 10.11 on a backup has the history as well.

## Good to know

- BloodQL is tested with MariaDB 10.6, 10.11, 11.4, 11.8 and 13.1
- Costliest statements needs `performance_schema`, which most servers have turned off. The page shows the line for the settings that turns it on
- A copy into MySQL or any other database changes `uuid`, `inet6` and `vector` into the closest type it has there

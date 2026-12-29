# Work with Trino

Choose Trino when you add a database, or paste its address, such as `trino://ana@trino.example.com:8443/lake/sales`. The link that the driver for Java takes works too. The catalog comes first and the schema after it.

Sign in with a password, a token, or in the browser when your company has its own sign-in. The page opens once for all your tabs, and your keyring keeps the sign-in for the next time. Sign out in the connection settings lets somebody else in. A client certificate goes under Encryption.

## Catalogs

The sidebar shows the schemas of one catalog. Catalogs inside Space on the Server page lists all of them with what stands behind each, and Open changes to another one. A query reaches every catalog at once, and the editor knows them all. Type `shop.` and it suggests the schemas there, then the tables, then their columns.

```
select c.name, sum(o.total)
from lake.sales.orders o
join shop.public.customers c on c.id = o.customer_id
group by 1
```

## Rows

Trino gives the rows of a table in another order every time. BloodQL keeps each of them once while you scroll, also when many share the value you sort by.

A row inside a value shows the names of its fields. You edit, filter and copy it in that form.

```
{"city": "Oslo", "zip": "0150"}
```

Trino knows no keys. An edit finds its row by all of its values, and is not saved when more than one row looks the same. What can change depends on the catalog. Iceberg takes everything, PostgreSQL behind Trino needs a primary key, and some catalogs only read.

## Tables of a lake

A new table in a lake also takes its file format, its partitions and the order inside a file. Partitions of Iceberg can use a function, such as `day(created_at), bucket(customer_id, 16)`.

Space shows the size of every Iceberg table with its files, partitions, deleted rows and last change. It also cleans up.

- **Join small files** makes a few large files out of many small ones
- **Delete old versions** drops versions older than seven days
- **Delete lost files** deletes files that belong to no version
- **Analyze** counts values, so queries find a better way
- **Refresh** brings a materialized view up to date

## What a query did

Explain shows the plan with its stages and what each of them read. Measured, it says where the time went and what waited for what.

## Good to know

- Most catalogs save each change by itself, so several statements are not undone together
- A table goes into any other database and back, with types that the catalog behind it takes
- Agents and the assistant only read until you allow more, and Trino itself refuses a write in that mode
- A user who may not read the catalog called system still gets everything except Costliest statements and Running now

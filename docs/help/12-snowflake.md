# Work with Snowflake

Choose Snowflake when you add a database, or paste its address, such as `snowflake://ana@acme/SHOP/PUBLIC?warehouse=WH&role=ANALYST`. A bare account name gets `.snowflakecomputing.com` after it. The database comes first and the schema after it.

Snowflake signs in with a token. It can be a programmatic access token, an OAuth access token, or a key-pair JWT that you made elsewhere. BloodQL sends a token only over an encrypted connection, and keeps it in your keyring.

Unquoted names fold to capitals, as Snowflake does, so `orders` is `ORDERS`. A name that keeps small letters needs double quotes. The examples write names in capitals, such as `SHOP/PUBLIC` and `ORDERS`.

## Schemas, tables and columns

The sidebar shows the schemas of the database in your connection, with their tables, views and columns. There is no separate catalog to choose. A query runs in the database and schema of the connection, or in the one that the statement names.

```sql
select CUSTOMER, sum(TOTAL) as TOTAL
from ORDERS
group by 1
```

`use database`, `use schema`, `use warehouse` and `use role` change the connection for the statements that follow. BloodQL recognises them itself and sends nothing for them.

## Queries and rows

Snowflake answers a statement in parts. BloodQL asks for each next part while the result is read, and stops when the result is complete or when you have enough rows.

A statement that takes long enough to still be running comes back in the background. BloodQL asks about it until it is done. Stop ends it on the server too, and the next statement runs in the same connection.

## Read only

With read only on, BloodQL refuses a statement that is not a read before sending it. Snowflake runs each statement by itself and has no read-only transaction, so a login that may write can still write when it is used elsewhere.

## Good to know

- There is no driver to install, and no browser sign-in. A key-pair sign-in uses a JWT that you make elsewhere
- Changing rows and tables, import, explain, sizes, backups and the Server page do not work with Snowflake yet. Copying rows out and exporting a query result do
- Agents and the assistant follow the same read-only rules as the editor
- A statement that uses a table outside the current database must name that database in the statement

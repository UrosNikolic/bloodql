# Reading columns through SQL

A connection can have rules for columns that are hard to read as they are stored. A rule names the columns and gives any SQL expression. The table then shows what the expression returns.

There are no rules until you write one. Right-click the name of a column and choose Read through SQL, or open the settings of the connection and choose Columns.

## Columns

| You write | It is about |
| --- | --- |
| `notes` | Every column with this name |
| `*_secret` | Every column whose name ends this way |
| `patients.*` | Every column of one table |
| `clinic.patients.notes` | One column |
| `bytea` | Every column of this type |

Separate several with commas. Primary keys always show as stored.

## Read with

`{value}` stands for the column. Every other word in braces is a value of your own, and BloodQL asks for it below the rule. A secret value goes to the system keyring and is sent beside the statement, never inside it. Other columns of the same row are written by their name.

| For | Expression |
| --- | --- |
| Your own function, with the key version in the row | `open_text({value}, {key}, key_version)` |
| One version for everything | `open_text({value}, {key}, {version})` |
| `pgcrypto` | `pgp_sym_decrypt({value}, {key})` |
| A function that returns bytes on Postgres | `convert_from(open_bytes({value}, {key}), 'UTF8')` |
| MySQL | `aes_decrypt({value}, {key})` |
| Packed text on ClickHouse | `base64Decode({value})` |

## When several rules fit

The first rule is used. When it fails, every rule is tried on one value of each column, and the first that works is kept until you disconnect. A column that no rule can read shows as stored, and BloodQL says why once.

MySQL returns null for a wrong key instead of an error, so a wrong key there shows as null.

## What stays the same

Sorting and filters work on what is stored. A column that is read by a rule cannot be edited. Choose Show as stored in the menu of the column to change it. Agents always get what is stored. An agent can propose a rule, which opens for you to read and save, and you type its key yourself. When they ask how the connection is set up, they see your rules with dots where you wrote a text, so a key inside an expression stays with you.

A database server that logs every statement with its values also logs the key. That is a setting of the server.

## In the file

```toml
[[connection.read]]
columns = "bytea"
with = "open_text({value}, {key}, {version})"

[[connection.value]]
name = "key"
secret = true

[[connection.value]]
name = "version"
text = "2"
```

Both parts stand below their `[[connection]]` in `connections.toml`.

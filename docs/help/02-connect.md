# Connect to a database

Choose Add a database from the list at the top of the sidebar. Paste an address such as `postgres://ana@db.example.com/shop`, or fill in the fields. Test tries it and says which step failed and what to do about it.

## Bring your connections along

Search for Import from another app. BloodQL reads the connections of DBeaver, DataGrip, DBX, pgAdmin and TablePlus, with their tunnels, and the folders of DBX.

## Servers that are out of reach

The Network page of a connection goes through SSH, with one or more servers on the way, a SOCKS or HTTP proxy, or a command of your own that makes the tunnel. Write several jump servers with commas between them, first the one you reach first. Your OpenSSH settings and keys work as they are, and an SSH agent that listens somewhere else, such as the one of 1Password, only needs the path of its socket. With a jump server on the way, BloodQL asks for the SSH password every time and keeps none. A SQLite file on another computer opens over SSH too, and all it needs there is Python 3.

## DuckDB

Choose DuckDB and give the path of the file. The first time BloodQL offers DuckDB's own engine, which is one click. Work with DuckDB has the rest.

## MariaDB

Choose MariaDB or paste an address such as `mariadb://ana@db.example.com/shop`. Every way it has to sign in with a password works, `ed25519` and PARSEC included. When you call it MySQL by mistake, BloodQL notices and gives it the right name. Work with MariaDB has the rest.

## SQL Server

Choose SQL Server or paste an address such as `sqlserver://ana@db.example.com/shop`. A connection string of .NET, ODBC or Java works as it is, such as `Server=db.example.com;Database=shop;User Id=ana;Password=…`. One of several servers on a computer is written with its name, as in `db.example.com\SALES`, and BloodQL asks for its port.

A user such as `ana` is a login of SQL Server, and `CORP\ana` is a Windows account. Without a user and a password it signs in with the Kerberos ticket of your computer, which `kinit` gets. For Microsoft Entra, leave the user empty and let a command give the token, such as `az account get-access-token --resource https://database.windows.net/ --query accessToken -o tsv`.

The strictest choice under Certificates wants a certificate that is made out to the name of the server. For one with a certificate of its own, choose that file there.

`GO` on a line of its own ends a batch, and `GO 5` runs it five times. A batch with several answers shows all of them. The lists come at once, also while somebody else has a change to a table open.

Costliest statements and Running now need the right to look at the server. Without it the page shows the one statement that an administrator can run for you.

## Cloudflare D1

Choose SQLite, then Cloudflare D1, and fill in the account ID, the database ID and an API token that may edit D1. Cloudflare shows both IDs on the page of the database. An address such as `d1://account/database` works too, and so does the one that the API of Cloudflare has for the database. The token is kept like any password.

Tables, edits, queries, boards, the diagram, imports, copies and agents work as they do with a file. Changes that you save together all happen or none of them does. A transaction cannot stay open, so run everything from begin to commit at once. Backups, sizes and settings are in the dashboard of Cloudflare.

## Convex

Choose Convex and paste the Cloud URL of the deployment and its deploy key, both from its settings in the dashboard. Copy the whole address, because the region is part of it. A server of your own takes an address such as `http://127.0.0.1:3210` and its admin key. Work with Convex has the rest.

## Trino

Choose Trino and fill in the host, the catalog and the schema. Sign in with a password, with a token, or in the browser when your company has its own sign-in. Trino takes all three only over an encrypted connection. Work with Trino has the rest.

## Passwords

They stay in the keyring of your computer and are never written to a file. If there is no keyring, BloodQL asks when it connects. On Linux it reaches the keyring through `secret-tool`, which Ubuntu and Debian leave out, and `sudo apt install libsecret-tools` brings it. A password can also come from a command, which fits 1Password, Bitwarden, Vault and AWS.

## Certificates

The Certificates page says how strict to be. Required keeps others from reading along, and does not check who the server is. The strictest choice checks that too, so take it for a server that you reach over the internet. A connection that is refused says why.

## For every session

A connection can run SQL right after connecting, such as `set search_path = sales`. It can stop reading after a time you choose, disconnect when nobody uses it, and get by with a single session where a server allows no more.

## Keep them apart

A name, a label, a colour, a folder and even a theme of its own make it plain which database is open. Copy link in its menu gives you the address without the password, and Export the connections writes all of them to a file, also without passwords.

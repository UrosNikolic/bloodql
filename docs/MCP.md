# Connect an agent

Open Agents in the app, choose your agent and press "Add it for me". It shows the lines first, changes nothing else in that file, and can be undone.

Or run one of these.

```sh
claude mcp add --scope user bloodql -- bloodql mcp
codex mcp add bloodql -- bloodql mcp
```

On a Mac the program is inside the app, so write `/Applications/BloodQL.app/Contents/MacOS/BloodQL` in place of the last `bloodql`.

Then ask it to add a connection. BloodQL opens the filled in form, and you type the password and save.

## You decide what it may do

Every new connection is closed to agents until you open it under Agents. You choose for each connection whether they stay out, only read, or may also change things after asking you. When one wants a change, you see the SQL and how many rows it touches, and it waits for your yes.

## SQL Server

Give `add_connection` a link such as `sqlserver://reader@db.example.com/shop`. The person enters the password in BloodQL. Both `add_connection` and `update_connection` accept `server_certificate` for an exact match. Use `sqlserver` for the engine in `plan_schema`.

Use schema names such as `sales.orders` and T-SQL for queries. For a read-only login, grant only the permissions it needs on the server. Changes need the same approval as in the app. Some server views need extra permissions. Stopping someone else's work ends their whole session. Backups are written by the server on its own disks, and plans come with the index the server would like to have.

## Agents that need an address

```sh
bloodql mcp --http
```

It listens on this computer only, at `http://127.0.0.1:7717/mcp`, and says what to enter. The token is in `agents.token` in the config folder. Another port goes behind `--port`.

## Teradata

Use `add_connection` with a link such as `teradata://reader@SampleDSN`. The person supplies the password in the app. After they grant read access, use `run_query` with one SELECT, for example `SELECT 42 AS answer`. See [ODBC setup and limits](SETUP.md#teradata-through-odbc-experimental).

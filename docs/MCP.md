# Connect an agent

Open Agents in the app, choose your agent and press "Add it for me". It shows the lines first, changes nothing else in that file, and can be undone.

Or run this from the project folder.

```sh
claude mcp add --scope user bloodql -- "$PWD/build/bloodql" mcp
codex mcp add bloodql -- "$PWD/build/bloodql" mcp
```

Then ask it to add a connection. BloodQL opens the filled in form, and you type the password and save.

## You decide what it may do

Every new connection is closed to agents until you open it under Agents. You choose for each connection whether they stay out, only read, or may also change things after asking you. When one wants a change, you see the SQL and how many rows it touches, and it waits for your yes.

## Agents that need an address

```sh
build/bloodql mcp --http
```

It listens on this computer only, at `http://127.0.0.1:7717/mcp`, and says what to enter. The token is in `agents.token` in the config folder. Another port goes behind `--port`.

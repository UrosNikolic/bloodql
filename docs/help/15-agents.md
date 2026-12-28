# Work with agents

Open Agents, choose yours and press Add it for me. You see the lines first, and it can be undone. Claude Code, Codex, Cursor, VS Code and everything else that speaks MCP works.

## What they may do

A new connection is closed to agents. You decide for each one whether they stay out, only read, or may change things after asking.

When an agent wants to change something, you see the SQL and how many rows it touches, and it waits for your yes. The change then runs in a session of its own, so nothing the agent did before can lead it to another table.

## What to ask for

- Build me a board about sales by country
- Why is this query slow
- What links customers to refunds
- Make a theme that looks like the sea
- Show me the encrypted notes, and I will type the key

Agents can do what you can do in the window. Everything they did is listed under Agents.

## Agents that need an address

`bloodql mcp --http` listens on this computer only and says what to enter.

## Hidden data

What is hidden from the screen as personal is hidden from agents too. BloodQL goes by the name of the column and by what the value looks like, so a query that takes a value apart can still show pieces of it. For data that nobody may see, give the agent a connection with a user of its own that cannot read those columns.

The columns of a file you want imported can be read by an agent without asking, and its values can not.

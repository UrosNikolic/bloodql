<p align="center">
  <picture>
    <source media="(max-width: 600px)" srcset="docs/pictures/hero-phone.svg">
    <img src="docs/pictures/hero.svg" width="100%" alt="BloodQL, the fastest open source database GUI. PostgreSQL, MySQL, SQLite and ClickHouse. Count Starcula, a small red star drop with fangs, floats over a city at night.">
  </picture>
</p>

<p align="center">
  <a href="https://bloodql-landing.unikolic94.workers.dev/download"><picture><source media="(prefers-color-scheme: dark)" srcset="docs/pictures/take-macos-dark.svg"><img src="docs/pictures/take-macos-light.svg" height="54" alt="Download for macOS"></picture></a>
  &nbsp;
  <a href="https://bloodql-landing.unikolic94.workers.dev/download/linux"><picture><source media="(prefers-color-scheme: dark)" srcset="docs/pictures/take-linux-dark.svg"><img src="docs/pictures/take-linux-light.svg" height="54" alt="Download for Linux"></picture></a>
</p>

<p align="center">
  Free and open source, for Macs with Apple Silicon and Linux on x86-64
</p>

<p align="center">
  <a href="#get-it"><b>Get it</b></a> &nbsp;&nbsp; <a href="#turn-any-query-into-any-dashboard">Dashboards</a> &nbsp;&nbsp; <a href="#give-your-agent-the-wheel-and-keep-the-brakes">Agents</a> &nbsp;&nbsp; <a href="#go-on-compare-us">Compare</a>
</p>

## Fast as fuck, boy

If you like slow apps, this one isn’t for you. Our slowest open against the fastest of three other open source apps, running here in real time.

<p>
<picture>
  <source media="(max-width: 600px) and (prefers-color-scheme: dark)" srcset="docs/pictures/race-dark-phone.svg">
  <source media="(max-width: 600px)" srcset="docs/pictures/race-light-phone.svg">
  <source media="(prefers-color-scheme: dark)" srcset="docs/pictures/race-dark.svg">
  <img src="docs/pictures/race-light.svg" width="100%" alt="BloodQL opens in 73 ms at its slowest. At their fastest, Beekeeper Studio takes 1,909 ms, DbGate takes 3,735 ms, DBeaver takes 4,364 ms.">
</picture>
</p>

<p>
<picture>
  <source media="(max-width: 600px) and (prefers-color-scheme: dark)" srcset="docs/pictures/numbers-dark-phone.svg">
  <source media="(max-width: 600px)" srcset="docs/pictures/numbers-light-phone.svg">
  <source media="(prefers-color-scheme: dark)" srcset="docs/pictures/numbers-dark.svg">
  <img src="docs/pictures/numbers-light.svg" width="100%" alt="0 dropped frames scrolling a million rows. 104 MB of memory, where the others take 615 MB and up. $0 for every feature and your whole team.">
</picture>
</p>

[How we measured](docs/SPEED.md), so you can check it yourself.

## Fling a million rows

From the first row to the last in one pull. This is the real app on a real PostgreSQL table.

<p>
<picture>
  <source media="(max-width: 600px) and (prefers-color-scheme: dark)" srcset="docs/pictures/million-dark-phone.webp">
  <source media="(max-width: 600px)" srcset="docs/pictures/million-light-phone.webp">
  <source media="(prefers-color-scheme: dark)" srcset="docs/pictures/million-dark.webp">
  <img src="docs/pictures/million-light.webp" width="100%" alt="Scrolling through a table with a million orders, down to the last row">
</picture>
</p>

## 640 tables, open in 62 ms

That is the slowest of 11 clicks. Zoom out and see your whole company. Dive in and every link of a table lights up.

<p>
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/pictures/schema-dark.webp">
  <img src="docs/pictures/schema-light.webp" width="100%" alt="A diagram of 640 tables opens at once, zooms out to all of them and dives into orders with its links lit">
</picture>
</p>

## Turn any query into any dashboard

Type a few lines, get a chart. Or tell Claude what you want and watch it land in your open window.

```
number "Revenue" {
  format usd
  sql select date(created_at), sum(total) from orders group by 1 order by 1
}
bar "Orders by country" {
  width 8
  sql select country, count(*) as orders from orders group by 1 order by 2 desc limit 10
}
```

<p>
<picture>
  <source media="(max-width: 600px) and (prefers-color-scheme: dark)" srcset="docs/pictures/board-dark-phone.webp">
  <source media="(max-width: 600px)" srcset="docs/pictures/board-light-phone.webp">
  <source media="(prefers-color-scheme: dark)" srcset="docs/pictures/board-dark.webp">
  <img src="docs/pictures/board-light.webp" width="100%" alt="A dashboard with revenue, orders, returns, a line chart, a ring and a table">
</picture>
</p>

### Yes, this is a dashboard too

Every window is an order. The light goes on when it ships, and the moon is the day’s revenue. The whole city is one text file.

<p>
<picture>
  <source media="(max-width: 600px) and (prefers-color-scheme: dark)" srcset="docs/pictures/night-dark-phone.webp">
  <source media="(max-width: 600px)" srcset="docs/pictures/night-light-phone.webp">
  <source media="(prefers-color-scheme: dark)" srcset="docs/pictures/night-dark.webp">
  <img src="docs/pictures/night-light.webp" width="100%" alt="A dashboard that draws a city at night, where every lit window is a shipped order">
</picture>
</p>

## Give your agent the wheel and keep the brakes

Plug in Claude Code, Codex, Cursor or VS Code [over MCP](docs/MCP.md). They read your schema, write the query and build the board. Before they change a row, they ask you.

<p align="center">
  <picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/pictures/approve-dark.webp">
    <img src="docs/pictures/approve-light.webp" width="640" alt="Claude Code wants to change something. The app shows the SQL, says it changes 2 rows, and offers Deny and Allow once.">
  </picture>
</p>

## It knows why your query is slow

You get the reason in plain words. On PostgreSQL it even builds the missing index, times your query again and cleans up after itself.

<p>
<picture>
  <source media="(max-width: 600px) and (prefers-color-scheme: dark)" srcset="docs/pictures/plan-dark-phone.webp">
  <source media="(max-width: 600px)" srcset="docs/pictures/plan-light-phone.webp">
  <source media="(prefers-color-scheme: dark)" srcset="docs/pictures/plan-dark.webp">
  <img src="docs/pictures/plan-light.webp" width="100%" alt="A query plan. It says that all 222,527 rows of orders are read to keep 863, writes the missing index, tries it and shows how much faster the query gets.">
</picture>
</p>

## Paranoid mode for the scary database

Emails and phone numbers stay hidden. Changing a row takes typing the name of the connection. Walk away for five minutes and [it locks itself](docs/PROTECTION.md).

<p>
<picture>
  <source media="(max-width: 600px) and (prefers-color-scheme: dark)" srcset="docs/pictures/hidden-dark-phone.webp">
  <source media="(max-width: 600px)" srcset="docs/pictures/hidden-light-phone.webp">
  <source media="(prefers-color-scheme: dark)" srcset="docs/pictures/hidden-dark.webp">
  <img src="docs/pictures/hidden-light.webp" width="100%" alt="A customers table in production, with every email shown as dots">
</picture>
</p>

## Staging drifted, here’s the SQL

Put two schemas side by side and get the SQL that makes them match. If something would get lost, it tells you first.

<p>
<picture>
  <source media="(max-width: 600px) and (prefers-color-scheme: dark)" srcset="docs/pictures/compare-dark-phone.webp">
  <source media="(max-width: 600px)" srcset="docs/pictures/compare-light-phone.webp">
  <source media="(prefers-color-scheme: dark)" srcset="docs/pictures/compare-dark.webp">
  <img src="docs/pictures/compare-light.webp" width="100%" alt="Two schemas compared, with the differences on the left and the SQL on the right">
</picture>
</p>

## 41 themes and zero ugly ones

Or [bring your own](docs/THEMES.md) from Ghostty, kitty, iTerm2, Vim or Neovim.

<img src="docs/pictures/themes.webp" width="100%" alt="The same query in Tokyo Night, Dark red, Gruvbox, Rosé Pine Dawn, Catppuccin Mocha, Sky, Nord and Light">

## Go on, compare us

We read their docs so you don’t have to. [Every source is here](docs/COMPARED.md).

| | **BloodQL** | DBeaver | TablePlus | DataGrip |
|---|---|---|---|---|
| **Price** | **$0** | Community is free. PRO is $113 to $510 a year | $99 for one computer, $129 for two | €109 for the first year. Free for non-commercial use |
| **Licence** | **Open source, MIT** | Community is open source, Apache 2.0 | Proprietary | Proprietary |
| **Dashboards** | **Charts, or any UI you can draw in code** | Server charts from SQL. Charts of a result need PRO | Charts, tables and form fields on a canvas | A chart of one result |
| **AI agents over MCP** | **Locked out until you let them in, and changes wait for your yes** | PRO only. A database you share is open to changes by default | Can read and write by default. Changes ask first | Asks before it reads or changes |
| **Slow queries** | **Says why, tries the index, shows you the new time** | Draws the plan and marks the costly path | Plans as a picture, requested in 2018 and still open | Draws the plan as a tree or a flame graph |
| **SQL that makes two schemas match** | **Yes** | From Enterprise, $255 a year | Requested in September 2026, still open | Yes |

## Oh, and all this shit too

- **Spreadsheet editing** where fat fingers are welcome, since you see every change and its SQL before you save
- **Vim keys** in the editor and in the table, with your own `.vimrc`
- **Encrypted columns** read through any SQL function, with the key in your keyring
- **SSH and jump hosts** from the OpenSSH settings you already have
- **Your old connections** pulled over from DBeaver, DataGrip, pgAdmin and TablePlus
- **Any database into any other**, so PostgreSQL to ClickHouse is one table and one press on Copy
- **Reports while you sleep** by email or webhook, from a query or a dashboard
- **Backups** made with each database’s own tools, restored where nothing gets hurt
- **Parquet, Excel, CSV and JSON** in and out, without a converter in between
- **Your own AI model** in [a side panel](docs/ASSISTANT.md), and it sees nothing until you pick one

## Get it

One line on a Mac or on Linux, and it keeps itself up to date from there.

```sh
curl -fsSL https://bloodql-landing.unikolic94.workers.dev/install.sh | sh
```

On a Mac, press Command and Space, type Terminal, press Return and paste it there. BloodQL lands in Applications and opens.

Or take the file for [Linux](https://bloodql-landing.unikolic94.workers.dev/download/linux) or [macOS](https://bloodql-landing.unikolic94.workers.dev/download/macos). macOS blocks the file at first, since we skip Apple’s $99 a year club. Open BloodQL once and press Done, then press Open Anyway in System Settings, at the bottom of Privacy & Security. The line above needs none of that.

Want to build it yourself? Three lines and it’s yours.

```sh
git clone https://github.com/UrosNikolic/bloodql && cd bloodql
bin/setup
bin/run
```

[Setup and requirements](docs/SETUP.md) &nbsp; [Connect an agent](docs/MCP.md) &nbsp; [Protect a database](docs/PROTECTION.md) &nbsp; [Make a theme](docs/THEMES.md)

## Free means free

MIT. Every feature, your whole team, and nobody sees an invoice. Written in [Blood](https://github.com/anomalyco/blood), which is why it’s this quick and this small.

<p align="center">
  <br>
  <img src="docs/pictures/count.svg" width="120" alt="Count Starcula, asleep">
  <br>
  Count Starcula has counted all your rows
</p>

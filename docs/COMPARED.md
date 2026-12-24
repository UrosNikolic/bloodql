# Compared, with every source

What the table in the README says about other apps, and where we read it. All of it was read on 24 December 2026.

| | **BloodQL** | DBeaver | TablePlus | DataGrip |
|---|---|---|---|---|
| **Price** | **$0** | Community is free. PRO is $113 to $510 a year | $99 for one computer, $129 for two | €109 for the first year. Free for non-commercial use |
| **Licence** | **Open source, MIT** | Community is open source, Apache 2.0 | Proprietary | Proprietary |
| **Dashboards** | **Charts, or any UI you can draw in code** | Server charts from SQL. Charts of a result need PRO | Charts, tables and form fields on a canvas | A chart of one result |
| **AI agents over MCP** | **Locked out until you let them in, and changes wait for your yes** | PRO only. A database you share is open to changes by default | Can read and write by default. Changes ask first | Asks before it reads or changes |
| **Slow queries** | **Says why, tries the index, shows you the new time** | Draws the plan and marks the costly path | Plans as a picture, requested in 2018 and still open | Draws the plan as a tree or a flame graph |
| **SQL that makes two schemas match** | **Yes** | From Enterprise, $255 a year | Requested in September 2026, still open | Yes |

## Price

- **DBeaver** [Lite $113, Enterprise $255 and Ultimate $510 a year](https://dbeaver.com/edition/)
- **TablePlus** [Single $99, Combo $129, both bought once with a year of updates. A Black Friday code for 25% off was shown that day](https://tableplus.com/pricing)
- **DataGrip** [Yearly plan for individuals, €109 before tax, €115 from 1 February 2027](https://www.jetbrains.com/datagrip/buy/)

## Licence

- **DBeaver** [The licence of the Community Edition](https://github.com/dbeaver/dbeaver/blob/devel/LICENSE.md)
- **TablePlus** [Sold by licence. The public repository holds the issue tracker](https://github.com/TablePlus/TablePlus)
- **DataGrip** [The agreement of the Toolbox subscription](https://www.jetbrains.com/legal/docs/toolbox/user/)

## Dashboards

- **DBeaver** [Dashboards, in Community, Enterprise and Ultimate](https://dbeaver.com/docs/dbeaver/Dashboards/)
- **DBeaver** [Charts of a result, in Lite, Enterprise and Ultimate only](https://dbeaver.com/docs/dbeaver/Managing-Charts/)
- **TablePlus** [The objects of a metrics board](https://tableplus.com/docs/gui-tools/metrics-board)
- **DataGrip** [Switch to Chart, on the output of a query](https://www.jetbrains.com/help/datagrip/database-output-tool-window.html)

## AI agents over MCP

- **DBeaver** [“By default, a connection exposed through the local MCP server allows changes.” In Lite, Enterprise and Ultimate only](https://dbeaver.com/docs/dbeaver/Model-Context-Protocol-Server/)
- **TablePlus** [Connections start at Read & Write, and approval for queries that change data is on by default](https://tableplus.com/docs/preferences/mcp)
- **DataGrip** [Four levels of consent, required by default](https://blog.jetbrains.com/datagrip/2026/03/26/datagrip-2026-1-redesigned-query-files-data-source-templates-in-your-jetbrains-account-ai-agents-in-the-ai-chat-explain-plan-flow-enhancements-and-more/)

## Slow queries

- **DBeaver** [Execution plans as a graph, with the heavy route in red](https://dbeaver.com/docs/dbeaver/Query-Execution-Plan/)
- **TablePlus** [Request 228, opened 9 February 2018, open on the day we looked](https://github.com/TablePlus/TablePlus/issues/228)
- **DataGrip** [Query execution plan](https://www.jetbrains.com/help/datagrip/query-execution-plan.html)

## SQL that makes two schemas match

- **DBeaver** [Schema compare, in Enterprise and Ultimate only](https://dbeaver.com/docs/dbeaver/Schema-compare/)
- **TablePlus** [Request 3930, opened 9 September 2026, open on the day we looked](https://github.com/TablePlus/TablePlus/issues/3930)
- **DataGrip** [Schema comparison and migration](https://www.jetbrains.com/help/datagrip/schema-comparison-and-migration.html)

Found something that changed? Open an issue and we fix the table.

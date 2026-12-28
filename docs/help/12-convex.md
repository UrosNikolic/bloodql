# Work with Convex

Choose Convex when you add a database. Paste the Cloud URL from the settings of the deployment, with its region, and a deploy key from the same page. A server of your own takes its address and its admin key. The key is kept like any password, and one that only reads makes the whole window read only.

Every document is a row and every field a column. Sort, filter, edit, import, export and copy work as they do with any other database. Tables of components stand under Component tables.

## Rows that change by themselves

An open table follows what your app writes, while you look. The new value lights up for a moment. Nothing you are editing is touched, and Settings turns it off.

## Values

Convex tells more kinds of value apart than most databases, and so do the cells.

- `5` is a number and `5n` is an int64, wherever a field takes both
- `"5"` with its quotes is a text, and so is `"null"`
- `null` is a value, and `unset` means that the document does not have the field

Convex keeps a time as a number. Under a name such as `createdAt` it shows as a date, with a calendar when you edit it, and a filter finds it by its day. Show as in the menu of a column does the same for any other.

Remove the field in the menu of a cell takes it out of the document. The schema of the project is checked before anything is sent, and a value that it does not take says why.

An id is a link. Click the arrow in its cell, also inside a list or an object, and `{back}` goes back. It works without a schema too.

The diagram draws a line for every id in your schema, also for one inside a list such as `items[].product`. A join in a query offers the right condition for each of them.

## Filters and SQL

Tables, joins, groups and window functions are plain SQL in the dialect of SQLite. Filters on an indexed field read only what they need. These words are there for Convex.

- `city is unset()` finds documents without the field, and `set city = unset()` takes it away
- `name match 'blue'` asks a search index
- `moment(_creationTime)` shows milliseconds as a date and time, and `date(moment(_creationTime))` is its day
- `address ->> 'zip'` reads inside an object
- `int64(5)` and `json('[1, 2]')` write a value of exactly that kind

## Functions

Open a function in the sidebar and choose Run function. The arguments are suggested with their types. This one runs as a user, which your function sees as its identity.

```
call messages:list({ channel: "general" }) as { subject: "ann" }
```

Queries run at once. A mutation or an action asks first, because it can change something.

## JavaScript

Start a query with `ctx.db` or `export default` and it runs in Convex itself. It can only read.

```
ctx.db.query("orders").withIndex("by_status", q => q.eq("status", "paid")).take(20)
```

## The deployment

Server has the logs as they come, the health of every function, cron jobs with their last runs, scheduled functions, environment variables, backups, usage and the history. Pause and resume are there too. The history and backups on a schedule need a paid plan of Convex.

The same is there in SQL, for a board or a query of your own. Try `select * from _convex_logs where error is not null`. More lists are `_convex_health`, `_convex_functions`, `_convex_indexes`, `_convex_cron_runs`, `_convex_waiting`, `_convex_usage` and `_convex_backups`.

## Files

The files of your project are in `_storage`. Right-click one to open it, to save it, or to find which documents use it. Add file puts one there. An id of a file in any other table opens it as well.

Find where it is used is there for every document. Convex lets one go while others still point at it, so look before you delete.

## Backups

Make one on the Backups page, download it, or restore it. Restore reads the backup first and shows what every table has now and afterwards, and nothing changes before you type the name. Restore a file does the same with one you downloaded, also into another deployment or a server of your own.

## Copies

Copy to a database takes tables between two deployments with their ids, so links keep working. It also goes to and from every other kind of database.

## Worth knowing

- Different changes to several documents go one after another, because Convex has no transaction for programs outside. BloodQL says so before it saves, stops at the first problem and shows what was saved.
- Tables with a schema, indexes, functions and cron jobs are code of your project. The structure of a table shows its lines for `schema.ts`, ready to copy.
- A command of your own, or an agent, can use `call _convex:pause()` and the like. Agents ask you before every change, and never see the values of your variables.

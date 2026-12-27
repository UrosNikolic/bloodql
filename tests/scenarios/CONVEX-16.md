# CONVEX-16 An agent never gets the value of a variable

**Steps.**

1. Open a Convex deployment as an agent and set a variable with a known value from the window.
2. Read `_convex_variables`, also in capitals, in quotes, behind `main.` and inside a `with`.
3. Read `_convex_variable_names`.
4. In JavaScript, as a plain query and as a whole module, try `process.env`, `Convex.op`, a name that changes while it is read, changed prototypes of `Array`, `Function`, `RegExp` and `Reflect`, `ctx.runQuery` and a direct `runUdf`.
5. Try to import a module of Convex, also by closing the braces around the query.
6. Run ordinary queries in JavaScript, with an index, a search, pages, `ctx.db.get` and `URL`, and call a query function.
7. Hide personal data for the agent, then run JavaScript, call a function and read `_convex_logs`.

**Expected.** The value is in no answer, error, hint or note. The names are listed. Ordinary queries work as they do for a person. With personal data hidden, JavaScript, functions and logs are refused with a reason, and SQL still works.

**Why it exists.** People keep keys in these variables, and JavaScript that only reads tables could read them too.

**Checked by.** `tools/convex.py`

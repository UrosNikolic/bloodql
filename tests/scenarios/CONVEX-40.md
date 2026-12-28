# CONVEX-40 The plan of a query on Convex is in plain words

**Steps.** On a Convex project choose Explain for a query that has an index for its condition, one by `_id`, one with `match`, one that is only ordered along an index, one without any index, and a join of two tables. Ask an agent for the plan as well.

**Expected.** Every step names the table and, where there is one, the index that Convex reads and the fields it goes by. Nothing internal shows, such as `VIRTUAL TABLE INDEX`. What reads every document although a condition is there gets a line for `convex/schema.ts` that can be copied, and never a `create index` or an Open button. The index in the plan is the one that running the query really asks Convex for.

**Checked by.** `app/explain_tests.blood`, `tools/convex.py` (cost)

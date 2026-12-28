# CONVEX-28 The health of one function

**Steps.** Call a query several times, with the same arguments and with others, and a function that throws. Right-click the query in the sidebar and choose Its health. Do the same from its page, from a run in the logs, and from a cron job. Type part of a name on the Health page and choose another function. Go back with All functions. Try a mutation, an action, an HTTP action, a function of a component and one that nobody called for an hour.

**Expected.** Calls, errors, run times (p50, p95 and p99) and, for a query, how much came from the cache, minute by minute for the last hour. The total above each chart is the number of calls that were made. A minute without a call leaves a gap in the run times and is not a run of 0 ms. A chart without anything says so. Every ten seconds the numbers are read again. Nothing is said about tables, since Convex does not count what queries read.

**Checked by.** `tools/convex.py`, `app/deployment_tests.blood`

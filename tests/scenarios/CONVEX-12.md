# CONVEX-12 The deployment itself can be read in SQL

**Steps.** On Convex read `_convex_logs`, `_convex_health`, `_convex_variables`, `_convex_usage`, `_convex_deployment`, `_convex_rights`, `_convex_history` and `_convex_backups`. Read the logs twice with a call between. Do the same with a new deployment that has no logs, and on a plan without history.

**Expected.** Every line of the logs is there once, with its function, who called it, how long it took and what it said. An empty log answers within a few seconds. A plan without history says so.

**Checked by.** `tools/convex.py`, `app/deployment_tests.blood`

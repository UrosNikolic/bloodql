# EXPLAIN-17 A plan names the settings that shaped it

**Steps.** On PostgreSQL run `set enable_seqscan = off` and `set work_mem = '64MB'`, then look at the plan of a statement, planned and measured. Do the same without these two.

**Expected.** The details of the first step list the settings that were changed. The advice says that Postgres is told to avoid whole tables, with the statement that turns it on again. With indexes turned off it offers no new index, since nobody could use that either. Without changed settings nothing is said. Try it measures the statement with all of them turned on. Use here turns them on for this tab, and says so once the server did it.

**Checked by.** `app/explain_tests.blood`, and `app/findings_tests.blood` on PostgreSQL 14 and 19, and `plan_settings` in `tools/measure.py`

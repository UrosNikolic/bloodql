# SCHED-18 An agent schedules a query, and a person allows it

**Steps.** An agent asks to schedule a saved query. Say no, then ask again and allow it. Run it, let the agent read how that went, let it try to save other SQL under the same name, and end the schedule.

**Expected.** Nothing happens without a yes. The question shows when it runs, where the result goes and the SQL. The open window shows the schedule at once. The SQL that was allowed stays as it is.

**Why it exists.** A schedule runs when nobody is looking, so what was allowed has to be what runs.

**Checked by.** `scheduling` in `tools/measure.py`

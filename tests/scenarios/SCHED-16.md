# SCHED-16 A query is scheduled with the mouse

**Steps.** Open a saved query, choose Schedule, set weekdays at 7:15 with a notification, save, open it again, run it now and remove it. The system takes 0.4 seconds for each answer.

**Expected.** The timer is made and removed again. The window never waits.

**Why it exists.** Removing once left the timer in the system, because the work was thrown away when its session closed.

**Checked by.** `tools/measure.py`

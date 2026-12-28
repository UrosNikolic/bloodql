# CONVEX-29 Earlier runs of a cron job, and what components scheduled

**Steps.** Open Schedules and click a cron job that ran several times, and one that never ran. Let a function of a component schedule something. Look for it in the list, open it and cancel it. Leave the page while it is loading and come back.

**Expected.** The cron job shows its last runs with the time, how each ended and how long it took, and the reason of one that failed. What waits inside a component is in the list beside everything else, with its arguments, and Cancel cancels it. A project without components asks for nothing more.

**Checked by.** `tools/convex.py`, `app/deployment_tests.blood`

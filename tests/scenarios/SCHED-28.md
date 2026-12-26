# SCHED-28 Time zones are found on NixOS

**Steps.** Ask for a time zone when the first folder for time zones is missing, and for one that is nowhere.

**Expected.** It is read from the next folder. One that is nowhere is refused.

**Why it exists.** NixOS keeps time zones in `/etc/zoneinfo`, so every schedule with a named zone was refused there.

**Checked by.** `app/when.blood`

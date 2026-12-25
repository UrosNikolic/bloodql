# INSTALL-04 An AppImage tells others where its file is

**Steps.** Ask an app in an AppImage for the command that agents and schedules start, and do the same with other installs while the variable of some AppImage is set.

**Expected.** The AppImage names its own file. All others name the program.

**Why it exists.** An AppImage runs out of a folder that is gone when it ends, so a schedule that remembered it would never run.

**Checked by.** `app/db.blood`

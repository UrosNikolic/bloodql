# SCHED-05 A mistake in a schedule is named before it is saved

**Steps.** Try wrong ids, names, times, zones, formats and addresses.

**Expected.** Each is refused with its reason.

**Why it exists.** A schedule that can never work should not be saved.

**Checked by.** `app/schedules.blood`

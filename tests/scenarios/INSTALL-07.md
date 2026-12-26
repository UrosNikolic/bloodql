# INSTALL-07 An app from Nix tells others a name that stays

**Steps.** Ask an app in the Nix store for the command that agents and schedules start, with it installed for one person, for the whole computer and not at all.

**Expected.** It names the place that always leads to the newest version. Without one, it names the start script in the store.

**Why it exists.** Every version has a folder of its own in the store, which is cleaned up later. A schedule that remembered it would stop running.

**Checked by.** `app/db.blood`

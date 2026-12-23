# SAVE-03 Connections survive a restart

**Steps.** Save to a new folder, read it, then break the file.

**Expected.** They come back. A broken file is reported and never written over.

**Why it exists.** Saving again would lose every connection.

**Checked by.** `app/store.blood`

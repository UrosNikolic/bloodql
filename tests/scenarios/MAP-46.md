# MAP-46 Long names stay different in the diagram

**Steps.**

1. Open the diagram of a database with hundreds of tables whose names begin alike, such as `notifications_accounts` and `notifications_attachments`.
2. Zoom out until only the names are left, and in again.
3. Export the diagram as a picture.

**Expected.** A name that does not fit keeps its beginning and its end with … between them, so no two tables look the same because of the space.

**Why it exists.** With 400 tables whole columns read `notifications_a…`.

**Checked by.** `app/readable.blood`, and by hand with 400 tables

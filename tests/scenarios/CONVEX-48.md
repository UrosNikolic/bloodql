# CONVEX-48 A project with hundreds of tables opens at once

**Steps.**

1. Open a project with 400 tables that no schema describes, after a fresh start of the server.
2. Make a table, write a document with a new field into it, and drop it.
3. Take a field away from every document of a small table.
4. Let another program add a document with a new field, and ask for that field.
5. Open the logs of a project where no function ever ran.

**Expected.** The list of tables is there in about a second, and making or dropping one takes well under a second. Every table shows its fields, also a new one. A field that no document has anymore is gone. Empty logs say so after a second on a server of one's own.

**Why it exists.** Making one table looked at the documents of all others again, 2.4 seconds with 120 tables and far more with 400. A field that was taken away stayed as an empty column until the next start.

**Checked by.** `tools/convex.py`, check `crowd`, and by hand with 400 tables

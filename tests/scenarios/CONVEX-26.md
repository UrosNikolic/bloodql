# CONVEX-26 Documents come back with their own ids and times

**Steps.**

1. Export a table of 30,000 documents with every kind of value to a JSON file, drop the table and import the file into a new one, with `_id` and `_creationTime` turned on.
2. Import it once more into the same table, which has documents now.
3. Import ids into a new table while an empty table has the number that they begin with, and then while a table with documents has it.
4. Import a file with something that is no id, with the id of another table, with the same id twice, and with a document that has none.
5. Import only `_creationTime`.
6. Stop an import at every moment, from its first request to its last one.

**Expected.**

- Every document is the same as before, with its id and its time. A `5` is still a number and has not become an int64, also deep inside of lists and objects.
- A table that has documents says that ids can only be kept in an empty one, and nothing in it changes.
- An empty table with the same number makes room and gets another number. One with documents is named, and the rows say that `_id` has to stay out.
- Every wrong id is listed with its row before anything is sent. When rows may be left out the others go in, and a document without an id gets a new one. The same id twice is told, and nothing goes in.
- A stopped import leaves nothing, not even an empty table, or it was done already and says so.

**Why it exists.** Documents point at each other by their ids, so a table that comes back with new ones has lost its links. The first run found that Convex reads a plain `5` in such a file as an int64.

**Checked by.** `tools/convex.py ids`

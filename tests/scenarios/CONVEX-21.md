# CONVEX-21 Files of rows into Convex

**Steps.**
1. Import a CSV with quotes, empty places, dates, yes and no, a list, an object and a whole number of 16 digits into a new table.
2. Import JSON lines and a JSON list that have the same field as a number, a text, null and nothing at all.
3. Import a CSV with columns that no document has yet into a table without a schema, then into one that `convex/schema.ts` describes.
4. Import values that the schema forbids: another literal, a list of the wrong kind, an object with a field too many or too few, a null, a missing field, an id that is none.
5. Import a column called `_id`, and a file into `_storage`.
6. Import 60,000 rows, and stop the same import at nine different moments. Then stop one 40 times within the first moments after it begins.

**Expected.**
- Every value has the type that was chosen. JSON keeps what it is. An empty place in a CSV is no field.
- A date in a field of numbers becomes milliseconds since 1970. A text of digits such as 007 stays a text.
- A number that JavaScript would round is refused with a way out.
- New fields are offered under their own names, but not where the schema names them all. Then the reason says to add them to `convex/schema.ts`.
- One value that does not fit keeps all of them out before anything is sent, with its line, its field and what the schema allows. With "Leave it out" only that row is missing.
- Every row arrives exactly once. A new table is gone again after a stop or a failure, also on a server so busy that it makes the table only after the stop. BloodQL goes on running.
- When Convex itself refuses something later, the message says how many documents are in already.

**Why it exists.** The loader once counted 60,000 rows and sent 16,384, since a batch may take fewer rows than it is offered. Convex cannot take a document back, so whatever can be known before has to be. A stop right behind the first question once ended BloodQL, on Cloudflare D1 too.

**Checked by.** `tools/convex.py bring`

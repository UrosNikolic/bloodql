# CONVEX-24 Convex is busy

**Steps.** Put a door between BloodQL and Convex that answers some requests the way a busy Convex does. Import 20,000 rows, read, change a document, and stop while it waits. Make a table on another connection and read it on this one.

**Expected.**
- Where Convex promises that nothing was kept, such as with too many writes a second, BloodQL waits and asks again. An import does so for up to 90 seconds, everything else for about six.
- Every row is there exactly once.
- A change is never sent a second time after an answer that promises nothing.
- When it gives up, it says what Convex said, and the connection stays open.
- Stop works at once.
- A table that somebody made a moment ago is found.

**Why it exists.** An import of 60,000 rows gave up at the first busy answer and took its table away again.

**Checked by.** `tools/convex.py busy`

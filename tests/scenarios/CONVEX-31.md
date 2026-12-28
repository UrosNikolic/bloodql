# CONVEX-31 Any id leads to its document

**Steps.** Open a table without a schema that keeps ids of other tables as plain text, in a list and inside an object. Choose such a cell, right-click it, and open the list in the value window. Point at an id there and click it. Go back. Try an id of a stored file, of a scheduled function, of a table inside a component, and a text that only looks like an id.

**Expected.** Every id of a table that is here has the link button and "Open in" with the name of the table, whether a schema says so or not. Inside a list or an object each id can be clicked, and pointing at it shows the table. It opens the table with only that document, and Back returns to where one was. The id of the document itself is no link, and neither is a text that is one letter off.

**Checked by.** `app/follow.blood`

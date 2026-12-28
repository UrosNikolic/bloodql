# CONVEX-41 An id inside a list or an object has its line in the diagram

**Steps.** Open the diagram of a project whose tables keep ids in a list, in a list of objects such as `items[].product`, in an object, in a record, and in a union of two tables. Point at a line and click it. Choose two such tables and Join. Write `join products on ` in a query and take the completion. Ask an agent for `diagram` and `join_path`.

**Expected.** Every such id has a line to its table, a union of two tables has two. The card names the place, as in `events.items[].product`, and says that the id stays when the document it points at is deleted. The join finds exactly the documents whose ids are in the list, through the primary key and not by reading all of them. A list within a list has no line. SQL and DBML for another database leave these links out, since nothing there could check them.

**Why it exists.** Only plain ids had a line, and most projects keep the products of an order in a list. The card also said that a row that is pointed at cannot be deleted, which Convex does not check.

**Checked by.** `tools/convex.py` (links), CONVEX-41 in `app/diagram.blood`, by hand

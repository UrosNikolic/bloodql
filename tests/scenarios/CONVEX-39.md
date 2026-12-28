# CONVEX-39 Make a table on Convex and delete it

**Steps.** Press the plus beside the search, choose New table, type a name and press Return. Do it again with a name that is taken, with an empty one, and with one that starts with `_`. Then right-click the new table and delete it. Try to delete a table that is in the schema of the project.

**Expected.** Return makes the table, and it is open afterwards. The window only asks for a name, since the documents make the columns. A name that Convex does not take says why and stays in the field. Deleting asks first and takes the table out of the list. A table of the schema says that the code of the project makes it.

**Why it exists.** Return did nothing after the name was typed.

**Checked by.** by hand

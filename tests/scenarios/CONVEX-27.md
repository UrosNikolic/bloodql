# CONVEX-27 Tables go from one Convex deployment into another and keep their links

**Steps.**

1. Copy customers, orders, products, loose and everything from one deployment into an empty one with **Copy tables**.
2. Do it again with a deployment that has the same project, whose tables are there and empty and have other numbers.
3. Copy a table onto one that has documents.
4. Copy a table under another name beside the one that has its documents already, alone and together with others.
5. Export a table of one deployment as JSON and import the file into the empty table of the other one.

**Expected.**

- Every document has the id and the time that it had, and every order still leads to its customer.
- The tables of a project keep their schema and their indexes, whatever numbers they had.
- Where ids cannot be kept the documents get new ones. The program says so before anything happens and names the tables, and says that links to them lead nowhere.
- The file brings the ids along by itself.

**Why it exists.** Bringing the data of production into a deployment for development is what people do most with two of them. With new ids every link would be broken without a word.

**Checked by.** `tools/convex.py twin` with a second deployment in `BLOODQL_CONVEX_TWIN` and its key in `BLOODQL_CONVEX_TWIN_KEY`

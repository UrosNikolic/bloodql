# MAP-45 The diagram of Convex starts with the tables of the project

**Steps.** Open Schema on a Convex project where nothing is linked to a file. Then choose `_storage` in the list, tick `_scheduled_functions`, and open a project with a field of type `v.id("_storage")`.

**Expected.** Only the tables of the project and of its components are drawn at first, as large as they fit. Choosing or ticking one of Convex's own tables puts it on screen. A linked `_storage` is there from the start, with its line.

**Checked by.** `tools/convex_window.py`

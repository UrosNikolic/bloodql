# PACK-03 Every library in the package is named with its licence

**Steps.** Make the package, then make it again after a library got a licence that is not on the list, and after another library was linked in.

**Expected.** The package has a file with every library, its version, its licence and the text of it. In the other two cases no package is made, and the reason names the library.

**Checked by.** `tools/packages.py`

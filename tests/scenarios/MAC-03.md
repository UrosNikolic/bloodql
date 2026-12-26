# MAC-03 No function has the name of a shared one

**Steps.** Go through the functions that belong to one C file alone, also those that only a Mac compiles, and compare their names with what the headers of that file declare.

**Expected.** No name is there twice.

**Why it exists.** The part for the Keychain had a function that later got a shared namesake. Linux built it, the Mac did not.

**Checked by.** `clashing_names` in `tools/regression.py`

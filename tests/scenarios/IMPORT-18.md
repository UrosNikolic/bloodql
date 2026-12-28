# IMPORT-18 A whole path pasted behind a folder takes its place

**Steps.** Open Import. The field has a folder already. Copy the path of a file from a terminal or the file manager and paste it, without marking what is there first. Do the same with a path in quotes, one with `~/` and a `file://` link, and in the folder of a backup and of a schedule. Type a second slash by hand.

**Expected.** The pasted path is the only one in the field, and the file opens. What is typed by hand stays as it is.

**Why it exists.** The path was put behind the folder, and there was no such file.

**Checked by.** `bin/test`, and by hand

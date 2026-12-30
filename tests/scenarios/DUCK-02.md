# DUCK-02 A file is only held while somebody here works on it, and two tabs share it

**Steps.** Open the same file in two connections and change it in both. Leave it alone for a moment, then open it with another program.

**Expected.** Both connections see each other's changes. The other program gets in once nothing runs here.

**Why it exists.** DuckDB lets in one program that writes, or many that read. An app that keeps a file open all day keeps everybody else out.

**Checked by.** `app/duck_tests.blood`, on files in the lab folder.

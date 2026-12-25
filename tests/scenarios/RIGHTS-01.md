# RIGHTS-01 A missing right is told apart from other errors

**Steps.** Compare what PostgreSQL, MySQL and ClickHouse say when somebody may not read a table with other errors. Ask for the grant for names with capitals and spaces.

**Expected.** Only a missing right counts as one. The grant names the table and the person the way that database writes them, and the schema too where that is what is closed.

**Checked by.** `app/denied.blood`

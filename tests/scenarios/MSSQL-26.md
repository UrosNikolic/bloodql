# MSSQL-26 Everything a SQL Server database holds

**Steps.** Open a database with functions, procedures, triggers, sequences, types, synonyms and a trigger on the whole database. Open each. Edit, rename and delete one of each kind. Rename something that others use. Compare the schema with an empty one, run what it takes, and compare again.

**Expected.** Each is listed in its own group with what it takes. Its page tells its parameters, its owner, who may use it and its definition. Edit gives a statement that runs. The rename lists procedures, functions, triggers, defaults, rules, computed columns and synonyms that say the old name. After the comparison ran, only an encrypted procedure still differs, and it says that its script could not be read.

**Why it exists.** Only tables and views were listed, so most of what a SQL Server database is made of could not be seen.

**Checked by.** `app/sqlserver_tests.blood`

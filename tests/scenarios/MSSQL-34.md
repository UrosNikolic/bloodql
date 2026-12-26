# MSSQL-34 Users, roles, rights and denials on SQL Server

**Steps.** On the Server page under Users make a role and a user whose name has a bracket and a space. Put the user into the role, let the role read a schema, let the user add to one table. Sign in as the user and try reading, adding and deleting. Deny the role something the user has. Put the user into `db_datawriter` and `db_denydatareader`. Give a new password, keep the user out, let the user in, delete the user, and make it again without a password. Try a weak password and a name whose login exists. In the window press New user, make a password and press Create, and look at a user with a denied right.

**Expected.** Each right shows whether it is the user's own, comes through a role, or is denied and by whom, and that is what happens after signing in. A denial wins. Giving the right at the place of the denial replaces it. Keeping out only closes this database, and deleting leaves the login on the server. A weak password is refused with the server's rule. A login that exists says that the password can stay empty. Nothing stays half made. What comes with the server cannot be changed. In the window a denied right has a red cross, which nothing else has, and the new user is opened at once.

**Why it exists.** The page only read SQL Server's users, left out denials, and took the server's own views for a right on everything.

**Checked by.** `app/sqlserver_tests.blood`

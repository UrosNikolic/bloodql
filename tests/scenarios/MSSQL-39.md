# MSSQL-39 A user who may not look at the server is told which right is missing

**Steps.** Connect as a user who may only read tables. Open Costly queries and Running now, and let an agent ask for both. Run the statement that is offered as an administrator and refresh.

**Expected.** Instead of the server's refusal there is a page that says what is missing, with one statement that gives the right to exactly this user, and an agent gets the same words. After the statement ran both show their lists.

**Why it exists.** SQL Server 2022 names a smaller right for each list, and giving them one after the other takes several rounds. The older right has them all.

**Checked by.** `app/server_tests.blood`

# PLAN-05 A plan is shown in place of the database, which comes back the way it was

**Steps.** Move a table, select one and search. Then open a plan, change something in it, and close it. Open files with a mistake, without a table, and one that is not there.

**Expected.** The list, the search and the diagram are about the plan while it is open. Queries, checks and the assistant still know only the database. Closing the plan brings back the places, the selection and the search. A file that cannot be opened says why and changes nothing.

**Checked by.** `app/sketch.blood`

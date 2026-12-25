# PLAN-08 What becomes of the rows goes with the plan

**Steps.** Read SQL and DBML with on delete and on update rules, and write the plan as SQL and DBML.

**Expected.** Every rule is kept in both forms, and set default is not taken for the default of the column. MySQL gets no set default, since it does not know it.

**Checked by.** `app/plan_sql.blood`

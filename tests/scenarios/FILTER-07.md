# FILTER-07 one more condition is added without brackets, and never twice

**Steps.** Choose Only rows with this value and Hide rows with this value on tables with and without a filter.

**Expected.** The condition joins the others when they can be chosen, is not added a second time, and stands behind brackets when the filter was typed by hand. Hidden values keep the rows that have none.

**Checked by.** `app/where_tests.blood`

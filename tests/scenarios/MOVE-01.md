# MOVE-01 Tables go in the order in which they point at each other

**Steps.** Give the planner orders, order lines, customers and staff in a mixed order, and two tables that point at each other.

**Expected.** Customers come before orders, and orders before their lines. A table that points at itself is no problem. Two that point at each other both come, once each.

**Checked by.** `app/moving.blood`

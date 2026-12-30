# SERVER-08 The costliest statements of a server with thousands of them come at once

**Steps.** Run 3,000 different statements on MariaDB 10.6 and 13.1 and on MySQL 8.0. Open Costliest statements.

**Expected.** The page fills in under 150 ms.

**Why it exists.** The total beside the list was worked out in a way that took MariaDB 10.6 almost two seconds, and BloodQL then stood at the top of its own list.

**Checked by.** `app/server_speed_tests.blood`

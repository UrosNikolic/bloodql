# OTHERS-14 The same database in two apps

**Steps.** Import a database that two apps know, one of them with its password. Then import 5,000 at once.

**Expected.** It is one line, with the password. The list of 5,000 takes less than 100 ms.

**Checked by.** `app/gather.blood`

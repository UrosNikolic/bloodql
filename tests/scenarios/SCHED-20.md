# SCHED-20 A test before the first run

**Steps.** Set up an email, a webhook and a notification, and press Send a test in each without saving. Do it with a wrong password and a wrong address.

**Expected.** Something arrives that says it is a test, without anything from the database. What goes wrong is said in the words of the server.

**Checked by.** `tools/measure.py`

# SPACE-04 An action that keeps others out asks first

**Steps.** Run Rewrite the table on PostgreSQL. Do it on a read only connection, and on Production.

**Expected.** It asks and says who has to wait. Read only refuses with a message. Production asks for every action, and with its name where the connection wants that.

**Checked by.** app/spacepage.blood, tools/measure.py

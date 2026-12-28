# CONVEX-32 A backup is put back, and Convex makes them on a schedule

**Steps.** On the Backups page of a cloud deployment make a backup, change some documents, open the backup and choose Restore. Read the question, cancel it, choose Restore again, type the name and go on. Look at a table that is open meanwhile. Do the same with Restore a file and a backup that was downloaded, also into a server of your own and with a file that is no backup. Stop one while Convex reads it. Then open Schedule, turn on a backup every Monday, change its time, and turn it off.

**Expected.** Nothing changes before the name is typed. The question lists every table with how many documents it has now and afterwards, and those that lose some come first in red. After cancelling or stopping everything is as it was. All tables are replaced at once, and open tables show the new documents. A file that is no backup says so. The schedule shows when the next backup is made, and on a plan without schedules it says that this needs Pro. Agents cannot restore anything.

**Checked by.** `tools/convex.py`, `app/deployment_tests.blood`

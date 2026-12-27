# CONN-32 Databases, users and files have letters of every language

**Steps.** On every kind of server, create a database called `Žofia's café 日本 ☕_test` and a user called `Müller O'Neil`. Connect as that user to that database and ask where you are. Ask for a database `Ünbekannt` that is not there. Give certificate files in a folder such as `/home/müller`

**Expected.** It connects and both names come back exactly. The database that is not there is refused in the words of the server

**Why it exists.** Up to 0.9.16 the app ended when the name of a database, a user or a certificate file had a letter outside of plain English

**Checked by.** `app/letters_tests.blood`

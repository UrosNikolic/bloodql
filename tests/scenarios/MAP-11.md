# MAP-11 the script of a part can be run

**Steps.** Pick tables that point at each other and copy the script. Run it in an empty database.

**Expected.** Tables come before the ones that point at them. Tables in a circle get their links at the end. Names have quotes only where the database needs them.

**Checked by.** `app/diagram.blood`

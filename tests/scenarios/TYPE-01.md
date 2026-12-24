# TYPE-01 A type is told in few letters

**Steps.** Open a table with a type of its own from another schema, and with times that keep six digits. Look at its columns in the sidebar and in the diagram.

**Expected.** Types are short, and every column keeps its name.

**Why it exists.** `timestamp(6) without time zone` used to push the name of its column out of the sidebar.

**Checked by.** `app/main.blood`

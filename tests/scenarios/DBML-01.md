# DBML-01 A schema comes back the same from DBML

**Steps.** Copy a diagram as DBML and read it again. Use a schema with keys over two columns, enums, defaults, counting columns, and names with spaces and quotes.

**Expected.** The same tables, columns, types, defaults and links. Every name that needs quotes has them.

**Checked by.** `app/dbml.blood`, `tools/planning.py`

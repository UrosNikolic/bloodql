# SNOW-04 Values and their types arrive as they are

**Steps.** Against the pretend server run `select * from TYPES` and `select * from TYPES_V2`. Run `select ? as a, ? as b from ORDERS limit 1` with one whole number and one text binding. Run a statement that begins with a `//` comment, and one with `//` comment that holds a quote and a `?` before a real `?`. Read every column in the grid.

**Expected.** Text, numbers, true and false and null arrive as they are. The date reads `2024-02-29`, the time `01:01:01.5`, the timestamps `2024-02-29 12:34:56.789` with `+00:00` for the one with a time zone, and the bytes `\x0aff`. The largest whole number keeps every digit. The bound values come back in their columns. A `//` comment ends at the line, and a quote or `?` inside it neither ends the statement nor takes a binding.

**Why it exists.** In classic JSON Snowflake sends every value as text and measures dates, times and binary in its own units, and in jsonv2 it sends numbers, true, false and null as JSON values.

**Checked by.** `app/snowflake_tests.blood`, against `tools/pretend_snowflake.py`.

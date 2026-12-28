# FILTER-21 A filter that never ends says what is missing

**Steps.** Type a filter without its last quote, such as `title = 'a`, then one without its last bracket, and one with a bracket too many.

**Expected.** Under the filter it says which sign is missing, on every database. No part of the statement around the filter shows.

**Why it exists.** The database quoted the end of a statement that nobody had typed.

**Checked by.** `app/where.blood` and by hand

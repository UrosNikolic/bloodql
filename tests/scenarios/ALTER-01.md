# ALTER-01 Text typed as a type stays a type

**Steps.** Type ordinary types and defaults, then ones with a semicolon, an extra bracket, an open quote or a comment.

**Expected.** The ordinary ones are accepted. The others are refused before anything is sent.

**Checked by.** `app/changes_tests.blood`

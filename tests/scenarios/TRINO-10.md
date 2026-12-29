# TRINO-10 Every function that is offered is there, and every kept word is quoted

**Steps.** On Trino, take each function from the suggestions. Name a column with each word that Trino or another database keeps for itself.

**Expected.** The server knows every function. It takes every name the way the app writes it.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.

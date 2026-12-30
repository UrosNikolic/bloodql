# DUCK-12 A file of statements runs as one change, or leaves out what fails

**Steps.** Run a long script with a mistake in it, once as one change and once going on after mistakes.

**Expected.** As one change nothing is kept. Otherwise everything but the mistake is there, and the mistake is named with its line.

**Checked by.** `app/duck_load_tests.blood`, on files in the lab folder.

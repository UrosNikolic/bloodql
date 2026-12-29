# TRINO-03 A statement that is stopped ends on the server as well

**Steps.** On Trino, start a statement that runs for many minutes and stop it. Look on the server for it. Run another one.

**Expected.** It stops within three seconds, and within five it runs on the server no more. The next statement runs in the same session.

**Why it exists.** Leaving only the line would let the server go on for nobody.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.

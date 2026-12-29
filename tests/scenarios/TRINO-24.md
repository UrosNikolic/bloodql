# TRINO-24 A sign-in that runs out is renewed in the middle

**Steps.** Sign in on the page with a sign-in that is good for two seconds, set something in the session, wait until it ran out and run a query. Then let the company refuse, press Cancel while three tabs wait, stop a statement that waits and close a tab that waits.

**Expected.** The query asks for the sign-in again and then answers, and the session keeps what was set. A refusal is told in the words of the company. Cancel ends all three within a moment, and none asks again. Stopping and closing take the card away.

**Why it exists.** What the server refused never ran, so it can be sent again without a danger. Cancel took ten seconds at first, because a line that was cut looked like one that was lost.

**Checked by.** `app/browser_tests.blood` through `tools/private.py browser`.

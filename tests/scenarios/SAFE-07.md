# SAFE-07 Quotes that a server reads differently hide nothing

**Steps.** Switch a session to `NO_BACKSLASH_ESCAPES` and to `ANSI_QUOTES` on MySQL, and to `standard_conforming_strings = off` on PostgreSQL 14. Then only read, with statements that hide a call or a file behind a quote that ends elsewhere under each rule.

**Expected.** None of them reaches the server. Texts with a backslash and names in double quotes still work.

**Why it exists.** The check read a backslash one way whatever the server did, so `select 'a\' into outfile '…'` looked like one long text.

**Checked by.** `app/begin_tests.blood`

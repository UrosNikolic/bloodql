# NET-02 A proxy that does not work says why

**Steps.** Use a proxy that wants a password without one, one that is not there, a name that does not exist, a port that is not a number, an HTTP address for a SOCKS5 proxy, and a server the proxy cannot find.

**Expected.** Each one says which part is wrong in one sentence, and nothing waits longer than ten seconds.

**Checked by.** `app/ways_tests.blood` through `tools/private.py ways`

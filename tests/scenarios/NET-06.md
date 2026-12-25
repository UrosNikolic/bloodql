# NET-06 The certificate may have another name than the host

**Steps.** Use a full check with another name for the certificate, directly and through a proxy. Then look at what the server showed.

**Expected.** The name that is given has to be on the certificate, and nothing else will do. The app knows whom the certificate is for, who signed it and when it ends.

**Checked by.** `app/ways_tests.blood` through `tools/private.py ways`

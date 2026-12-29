# SSH-11 Sockets and IPv6 addresses on the far side

**Steps.** Through SSH, open Postgres by the folder of its socket and by the whole path, MySQL by its socket, and Postgres at an IPv6 address. Then try a socket and a port where nobody is, with every server and with encryption on and off.

**Expected.** All four open. Where nobody is, each engine says that SSH works, but no database answers behind it.

**Why it exists.** ssh was told a port for a socket, and took a part of an IPv6 address for the port. The words for a wrong port sounded like trouble in the server, and with encryption on they still did until Trino was tried.

**Checked by.** `app/secret_tests.blood`, which `tools/private.py` runs

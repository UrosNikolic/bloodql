# NET-03 A command makes the tunnel, however much it talks

**Steps.** Give a command with {port}, {host} and {server_port} that starts another program and writes thousands of lines. Then one that ends at once, one that does not exist, and a host with a semicolon in it.

**Expected.** The connection works and goes on working while the command talks. A command that ends shows its last line. The host never reaches the shell as anything but a name.

**Why it exists.** A tunnel that logs a lot fills the pipe it writes to and then stops for ever when nobody reads it.

**Checked by.** `app/ways_tests.blood` through `tools/private.py ways`

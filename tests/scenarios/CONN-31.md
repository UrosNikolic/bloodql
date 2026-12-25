# CONN-31 Numbers in the connections file need no quotes

**Steps.** Write `port = 56419` into connections.toml without quotes and connect.

**Expected.** The port is used, as with quotes. The same goes for a user, a database and a name of digits.

**Why it exists.** The number was passed over without a word, and 5432 was used in its place.

**Checked by.** `app/connection.blood`

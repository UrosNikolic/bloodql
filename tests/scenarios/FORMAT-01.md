# FORMAT-01 A UUID in bytes is read and written in every order

**Steps.** Show 16 bytes as a UUID in the plain order, in the order of MySQL's `uuid_to_bin(x, 1)` and in the one of .NET, written the way PostgreSQL, MySQL, SQL Server and SQLite write bytes. Type the UUID back in capitals, in braces and without dashes. Then try what is no UUID.

**Expected.** Every order gives the same UUID, and typing it gives exactly the stored bytes. Anything else shows as stored and is refused when typed.

**Checked by.** `app/formats.blood`

# TRINO-04 A link of Trino fills in everything

**Steps.** Paste links such as `trino://ana@db.example.com:8443/hive/sales` and `jdbc:trino://db.example.com:443/hive?user=ana&SSL=true`, also with a token. Copy the link of the connection and paste it again.

**Expected.** Server, port, catalog, schema, user and encryption are filled in. A token is known as one. The copied link has no secret in it and leads to the same place. A token is refused without encryption to another computer.

**Checked by.** `app/connection.blood`.

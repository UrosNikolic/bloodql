# Connect to a database

Choose Add a database from the list at the top of the sidebar. Paste an address such as `postgres://ana@db.example.com/shop`, or fill in the fields. Test tries it and says which step failed and what to do about it.

## Bring your connections along

Search for Import from another app. BloodQL reads the connections of DBeaver, DataGrip, DBX, pgAdmin and TablePlus, with their folders and tunnels.

## Servers that are out of reach

The Network page of a connection goes through SSH, with one or more servers on the way, a SOCKS or HTTP proxy, or a command of your own that makes the tunnel. Your OpenSSH settings and keys work as they are. A SQLite file on another computer opens over SSH too, and all it needs there is Python 3.

## Passwords

They stay in the keyring of your computer and are never written to a file. If there is no keyring, BloodQL asks when it connects.

## Certificates

The Certificates page says how strict to be. The strictest choice checks who the server is, and a connection that is refused says why.

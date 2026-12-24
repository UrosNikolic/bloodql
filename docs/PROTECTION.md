# Protect a database

The lock beside the name of a connection has three levels.

- **Open** asks before a change is saved, and leaves copying free
- **Careful** also asks once before rows are copied
- **Paranoid** hides personal data until you ask for it, wants the name of the connection before anything is changed, copied or exported, and locks after five minutes

Every part can be set by itself under All protection settings. What was copied or exported is listed in Settings under Safety.

Agents follow the same rules. By themselves they can only protect a database more, never less.

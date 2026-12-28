# Protect a database

The lock beside the name of a connection has three levels.

- **Open** asks before a change is saved, and leaves copying free
- **Careful** also asks once before rows are copied
- **Paranoid** hides personal data until you ask for it, wants the name of the connection before anything is changed, copied or exported, and locks after five minutes

Every part can be set by itself under All protection settings.

## Passwords in statements

A statement that sets a password, such as `alter user ana password …`, goes into the history without it.

## Production

Give a connection the label production and it is red everywhere, also when the sidebar is hidden.

## Read encrypted columns

Right-click the name of a column and choose Read through SQL. Give any expression, such as `pgp_sym_decrypt({value}, {key})`. The key goes to your keyring and is never part of the statement. Agents always get what is stored.

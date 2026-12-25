# Take care of a server

- **Costliest statements** shows what takes the most time
- **Running now** shows who runs what and who waits for whom, and can stop it
- **Notifications** listens to channels on PostgreSQL and sends to them
- **Space** shows what each table and index takes, and which indexes nobody uses
- **Users** shows who may do what, and changes it after a review
- **Server settings** shows what somebody changed and what it was before

## Clean up

Space offers what the database has for it, such as vacuum, analyze and rebuilding. It says first who has to wait, and runs in the background.

## Databases

Databases inside Space lists all of them with their size. Make, rename, open and delete them there. Deleting asks for the name.

# Make and change tables

New table in the plus above the sidebar asks for columns, types and keys, and shows the SQL while you fill it in.

## Columns, indexes and keys

Open a table and choose Structure. Add, rename and drop columns, change a type, and make indexes, keys, checks and triggers. As with rows, nothing happens until you save in the review.

The review says what a change costs. You see which lock is taken, whether the whole table is written again, and a gentler way where the database has one.

## Everything else in the database

Views, functions, procedures, sequences, enums, extensions, roles and more are listed below the tables. Open one to read its SQL, change it, and save it through the same review.

## Materialized views

Refresh in the menu of a materialized view brings it up to date. One that was never filled has Fill it instead. Where the view has a unique index, people can go on reading while it refreshes.

## Rename and drop

Both are in the menu of each thing, where the database allows them. Dropping or emptying a table on production asks for its name.

## What could be better

Space under Server points out unused and doubled indexes, foreign keys without an index, and tables that need a vacuum, with the numbers behind it.

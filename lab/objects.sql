-- One of every kind of thing Postgres can hold, in several schemas, with names that are hard to quote.
-- A line that ends in `-- since 12` or `-- before 12` is only for the servers it names. The lab leaves the others out.
\set ON_ERROR_STOP on
create schema sales;
create schema "Odd ""one";
create schema empty_one;
comment on schema sales is 'What we sell';
create type sales.mood as enum ('ok', 'it''s bad');
create domain sales.positive as int default 1 not null check (value > 0);
create type sales.pair as (a int, b text);
create type sales.span as range (subtype = int);
create sequence sales.counter increment 5 start 10;
create collation sales.plain from "C";
create function sales.add(a int, b int default 1) returns int language sql immutable as 'select a + b';
create function sales.add(a text) returns text language sql as 'select a';
create procedure sales.work(x int) language sql as 'select 1'; -- since 11
create aggregate sales.total(int) (sfunc = int4pl, stype = int, initcond = '0');
create operator sales.@+@ (leftarg = int, rightarg = int, procedure = sales.add);
create text search configuration sales.words (copy = pg_catalog.simple);
create text search dictionary sales.book (template = pg_catalog.simple);
create function sales.touch() returns trigger language plpgsql as 'begin return new; end';
create function sales.watch() returns event_trigger language plpgsql as 'begin end';
create table sales.parent (code text collate "C" primary key);
create table sales.items (
    id int generated always as identity primary key, -- since 10
    id serial primary key, -- before 10
    parent text references sales.parent on delete cascade,
    mood sales.mood not null default 'ok',
    price numeric(10, 2) check (price >= 0),
    twice numeric generated always as (price * 2) stored, -- since 12
    twice numeric, -- before 12
    during int4range,
    constraint no_overlap exclude using gist (during with &&),
    constraint one_price unique (parent, price)
);
comment on table sales.items is 'It''s for sale';
comment on column sales.items.price is 'In US dollars';
create index items_mood on sales.items (lower(parent), mood) include (price) where price > 5; -- since 11
create index items_mood on sales.items (lower(parent), mood) where price > 5; -- before 11
create trigger touched before update on sales.items for each row execute procedure sales.touch();
create rule quiet as on delete to sales.items do instead nothing;
alter table sales.items enable row level security; -- since 9.5
create policy cheap on sales.items for select using (price < 100); -- since 9.5
create table sales.parted (id int, day date) partition by range (day); -- since 10
create table sales.parted_2026 partition of sales.parted for values from ('2026-01-01') to ('2027-01-01'); -- since 10
create table "Odd ""one"."Table 日" (id int primary key, "a ""b" text);
create view sales.cheap as select id, price from sales.items where price < 5;
create materialized view sales.counted as select count(*) as n from sales.items;
create unique index on sales.counted (n);
create extension postgres_fdw;
create server far foreign data wrapper postgres_fdw options (host 'example.invalid');
create foreign table sales.away (id int) server far options (table_name 'here');
create publication news for table sales.parent; -- since 10
create event trigger watching on ddl_command_end execute procedure sales.watch();
grant select on sales.items to reader;
grant usage on schema sales to reader;
analyze;

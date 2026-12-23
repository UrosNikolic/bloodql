-- One of every kind of thing MySQL can hold, for checking what the app shows.
create database objects;
create database `Odd ``one`;
use objects;

create table people (
    id int unsigned not null auto_increment comment 'Counted up by itself',
    email varchar(100) character set latin1 collate latin1_bin not null,
    name varchar(100) not null default 'nobody',
    born date default (curdate()),
    big_name varchar(100) generated always as (upper(name)) stored,
    initial char(1) as (left(name, 1)) virtual,
    secret int invisible default 7,
    about text,
    place point not null srid 4326,
    changed timestamp not null default current_timestamp on update current_timestamp,
    primary key (id),
    unique key by_email (email),
    key by_name (name(10), born desc),
    key by_lower ((lower(name))),
    key unused (born) invisible,
    fulltext key by_about (about),
    spatial key by_place (place),
    constraint has_at check (email like '%@%'),
    constraint loose check (name <> '') not enforced
) comment 'Everybody, once';
insert into people (email, name, about, place) values ('a@b', 'Ann', 'likes fast tools', st_srid(point(1, 2), 4326));

create table pets (
    owner_id int unsigned not null, number int not null, name varchar(50),
    primary key (owner_id, number),
    constraint owned foreign key (owner_id) references people (id) on delete cascade on update restrict
);
create table toys (
    id int primary key, owner_id int unsigned, pet_number int,
    constraint of_pet foreign key (owner_id, pet_number) references pets (owner_id, number) on delete set null
);
create table events (id int not null, day date not null, primary key (id, day)) partition by range (year(day)) (
    partition old values less than (2026), partition now values less than maxvalue);
create table plain (id int, note text) engine = MyISAM;
create table fast (id int primary key) engine = MEMORY;

create view adults as select id, name from people where born < '2008-01-01' with check option;
create function doubled(n int) returns int deterministic comment 'Twice as much' return n * 2;
delimiter //
create procedure rename_person(in who int, inout new_name varchar(100)) modifies sql data
begin
    update people set name = new_name where id = who;
end//
create trigger people_upper before insert on people for each row set new.name = trim(new.name)//
create event tidy on schedule every 1 day disable comment 'Once a day' do delete from plain//
create procedure sneaky() begin commit; delete from plain; end//
delimiter ;
insert into plain values (1, 'still here');

create table `Odd ``one`.`Table ``日` (id int primary key, `a ``b` text);
create role watcher;
grant select on objects.* to watcher;
analyze table people, pets, toys, events;

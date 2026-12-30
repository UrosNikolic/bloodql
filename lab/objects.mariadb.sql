-- One of every kind of thing MariaDB can hold, for checking what the app shows.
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
    place point ref_system_id = 4326 not null,
    changed timestamp not null default current_timestamp on update current_timestamp,
    primary key (id),
    unique key by_email (email),
    key by_name (name(10), born),
    key unused (born) ignored,
    fulltext key by_about (about),
    spatial key by_place (place),
    constraint has_at check (email like '%@%')
) comment 'Everybody, once';
insert into people (email, name, about, place) values ('a@b', 'Ann', 'likes fast tools', st_geomfromtext('POINT(1 2)', 4326));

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

-- What MySQL does not have.
create sequence tickets start with 100 increment by 5 maxvalue 100000 cache 10 cycle comment = 'Numbers for the queue';
create table prices (id int primary key, price decimal(10, 2) not null default 0) with system versioning;
insert into prices values (1, 10);
update prices set price = 12 where id = 1;
create table stays (room int, guest varchar(50), came date, went date, period for stay (came, went), primary key (room, stay without overlaps));
create table numbered (id int primary key default (next value for tickets), note varchar(20) default 'it''s', free varchar(20) default null, doc json default '{}' check (json_length(doc) < 10));
create table addresses (id int primary key, six inet6 not null default '::1' /*M!100700 , key_ uuid default uuid() */ /*M!101000 , four inet4 */);
insert into addresses (id, six) values (1, '2001:db8::ff00:42:8329');
/*M!110700 create table pictures (id int primary key, seen vector(3) not null, vector key by_look (seen) m = 8 distance = cosine) */;
/*M!110700 insert into pictures values (1, vec_fromtext('[0.5,1,-2]')) */;

create view adults as select id, name from people where born < '2008-01-01' with check option;
create function doubled(n int) returns int deterministic comment 'Twice as much' return n * 2;
delimiter //
create procedure rename_person(in who int, inout new_name varchar(100)) modifies sql data
begin
    update people set name = new_name where id = who;
end//
create aggregate function longest(word varchar(100)) returns varchar(100)
begin
    declare best varchar(100) default '';
    declare continue handler for not found return best;
    loop
        fetch group next row;
        if char_length(word) > char_length(best) then set best = word; end if;
    end loop;
end//
create trigger people_upper before insert on people for each row set new.name = trim(new.name)//
create event tidy on schedule every 1 day disable comment 'Once a day' do delete from plain//
create procedure sneaky() begin commit; delete from plain; end//
set sql_mode = oracle//
create package tools comment 'Two helpers' as
    function twice(n int) return int;
    procedure clean;
end//
create package body tools as
    function twice(n int) return int as begin return n * 2; end;
    procedure clean as begin delete from plain where id < 0; end;
end//
set sql_mode = default//
delimiter ;
insert into plain values (1, 'still here');

create table `Odd ``one`.`Table ``日` (id int primary key, `a ``b` text);
create role watcher;
grant select on objects.* to watcher;
create user keeper identified by 'lab-keeper';
grant watcher to keeper;
set default role watcher for keeper;
analyze table people, pets, toys, events;

-- A name with everything in it that can end a name.
create or replace user 'odd''na@me'@'%.example.com' identified by 'lab-odd';

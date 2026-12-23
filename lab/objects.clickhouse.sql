-- One of every kind of thing ClickHouse can hold, for checking what the app shows.
create database objects;
create database `Odd ``one` comment 'A name to trip over';

create table objects.visits (
    day Date, shop LowCardinality(String), visitor UInt64 comment 'Never a real person', page String codec(ZSTD(3)), took UInt32 default 0, twice UInt32 materialized took * 2,
    loud String alias upper(page), secret String ttl day + interval 1 month,
    index by_page page type bloom_filter(0.01) granularity 4, projection by_visitor (select * order by visitor), constraint sane check took < 1000000
) engine = MergeTree partition by toYYYYMM(day) primary key (shop, day, visitor) order by (shop, day, visitor, page) sample by visitor ttl day + interval 1 year settings index_granularity = 4096 comment 'Everybody who came by';
insert into objects.visits (day, shop, visitor, page, took, secret) select toDate('2026-11-01') + number % 60, ['a', 'b'][1 + number % 2], number, concat('/p', toString(number % 10)), number % 100, 's' from numbers(1000);
create table objects.newest (id UInt64, name String, version UInt32) engine = ReplacingMergeTree(version) order by id;
create table objects.log (line String) engine = Log;
create table objects.stream (id UInt64, name String) engine = Kafka settings kafka_broker_list = '127.0.0.1:1', kafka_topic_list = 'news', kafka_group_name = 'lab', kafka_format = 'JSONEachRow';
create table objects.light (id UInt64, n Int32, note Nullable(String)) engine = MergeTree order by id settings enable_block_number_column = 1, enable_block_offset_column = 1;
insert into objects.light values (1, 10, 'one'), (2, 20, null);
create view objects.busy as select day, count() as n from objects.visits group by day;
create table objects.per_day (day Date, n UInt64) engine = SummingMergeTree order by day;
create materialized view objects.count_days to objects.per_day as select day, count() as n from objects.visits group by day;
create dictionary objects.names (id UInt64, name String default 'nobody') primary key id source(clickhouse(table 'newest' db 'objects')) layout(flat()) lifetime(min 60 max 120) comment 'Looked up often';
create table `Odd ``one`.`Table ``日` (id UInt64, `a ``b` String) engine = MergeTree order by id;

create function doubled as (x) -> x * 2;
create role watcher;
grant select on objects.* to watcher;
create row policy only_a on objects.visits for select using shop = 'a' to watcher;
create quota gently for interval 1 hour max queries = 100 to watcher;
create settings profile careful settings max_memory_usage = 1000000000 to watcher;
create named collection far as host = 'example.com', password = 'hidden-from-view';

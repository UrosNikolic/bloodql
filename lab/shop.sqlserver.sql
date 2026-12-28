-- The lab's made-up shop, with the same rows as shop.sql. $(orders) is set before this runs.
set nocount on;
create table customers (
    id bigint not null primary key,
    name nvarchar(200) not null,
    email varchar(200) not null unique,
    country char(2),
    created_at date not null
);
create table coupons (code varchar(20) not null primary key, [percent] int not null check ([percent] between 1 and 90));
insert into coupons values ('WINTER10', 10), ('SORRY15', 15), ('WELCOME5', 5);
create table orders (
    id bigint not null primary key,
    customer_id bigint not null references customers (id),
    status varchar(10) not null check (status in ('pending', 'paid', 'shipped', 'refunded', 'cancelled')),
    total decimal(12, 2) not null check (total >= 0),
    country char(2) not null,
    coupon varchar(20) references coupons (code),
    created_at datetime2(0) not null
);
go
with ten as (select v from (values (0), (0), (0), (0), (0), (0), (0), (0), (0), (0)) t(v)),
    n as (select top (iif($(orders) / 20 > 10, $(orders) / 20, 10)) convert(bigint, row_number() over (order by (select null))) as i from ten a, ten b, ten c, ten d, ten e, ten f, ten g)
insert into customers
select i, concat('Customer ', i), concat('customer', i, '@example.com'),
    choose(1 + (i * 31) % 7, 'US', 'GB', 'DE', 'NL', 'FR', 'SE', null), dateadd(day, i % 900, convert(date, '2024-01-01'))
from n;
with ten as (select v from (values (0), (0), (0), (0), (0), (0), (0), (0), (0), (0)) t(v)),
    n as (select top ($(orders)) convert(bigint, row_number() over (order by (select null))) as i from ten a, ten b, ten c, ten d, ten e, ten f, ten g)
insert into orders
select i, 1 + (i * 7919) % iif($(orders) / 20 > 10, $(orders) / 20, 10),
    choose(1 + (i * 13) % 7, 'paid', 'paid', 'paid', 'shipped', 'pending', 'refunded', 'cancelled'),
    (499 + (i * 104729) % 24500) / 100.0,
    choose(1 + (i * 17) % 6, 'US', 'GB', 'DE', 'NL', 'FR', 'SE'),
    case i % 9 when 0 then 'WINTER10' when 4 then 'SORRY15' when 7 then 'WELCOME5' end,
    dateadd(second, -($(orders) - i) * 47, convert(datetime2(0), '2026-12-22 23:59:16'))
from n;
create index orders_customer_id_idx on orders (customer_id);
create index orders_created_at_idx on orders (created_at desc);
exec sp_addextendedproperty 'MS_Description', N'One row per checkout', 'schema', 'dbo', 'table', 'orders';
exec sp_addextendedproperty 'MS_Description', N'In US dollars, tax included', 'schema', 'dbo', 'table', 'orders', 'column', 'total';
go
create view paid_orders as select * from orders where status = 'paid';
go
-- One row for every awkward value.
create table every_type (
    id int not null primary key, a_bit bit, a_tiny tinyint, a_small smallint, a_big bigint, a_decimal decimal(38, 10), a_money money, a_small_money smallmoney,
    a_real real, a_float float, a_char char(5), a_varchar varchar(20), a_long varchar(max), a_nchar nchar(5), a_nvarchar nvarchar(60), a_wide nvarchar(max),
    a_russian varchar(20) collate Cyrillic_General_CI_AS, a_utf8 varchar(60) collate Latin1_General_100_CI_AS_SC_UTF8, an_old_text text, a_binary binary(4), a_blob varbinary(max),
    a_date date, a_time time(7), a_datetime datetime, a_small_datetime smalldatetime, a_datetime2 datetime2(7), an_offset datetimeoffset(7),
    an_id uniqueidentifier, an_xml xml, a_variant sql_variant, a_place geography, a_shape geometry, a_branch hierarchyid, a_version rowversion
);
insert into every_type (id) values (1);
insert into every_type values
    (2, 1, 255, 32767, 9223372036854775807, 1234567890123456789012345678.0123456789, 922337203685477.5807, 214748.3647, 3.14159, 1.7976931348623157e308,
     'ab', 'twenty characters ok', replicate(convert(varchar(max), 'long '), 4000), N'日本', N'naïve 日本語 שלום 👩‍👩‍👧', N'wide 🩸', N'Жук', N'größe 🩸', 'old', 0x00ff10, 0x00ff10,
     '9999-12-31', '23:59:59.9999999', '9999-12-31T23:59:59.997', '2079-06-06T23:59:00', '9999-12-31T23:59:59.9999999', '2026-12-22T23:59:16.1234567+05:30',
     '01234567-89ab-cdef-0123-456789abcdef', N'<a b="1">é</a>', convert(decimal(5, 2), 1.25), geography::Point(44.8, 20.46, 4326), geometry::STGeomFromText('POLYGON ((0 0, 4 0, 4 4, 0 0))', 0), '/1/2.5/', default);
-- By itself, because all rows of one insert share their types.
insert into every_type values
    (3, 0, 0, -32768, -9223372036854775808, -0.5, -922337203685477.5808, -214748.3648, -0.1, -2.5e-300, '', '', '', N'', N'', N'', '', '', '', 0x, 0x,
     '0001-01-01', '00:00:00', '1753-01-01', '1900-01-01', '0001-01-01', '0001-01-01T00:00:00+00:00', '00000000-0000-0000-0000-000000000000', N'', N'text', null, null, '/', default);
go
if suser_id('reader') is null create login reader with password = 'Lab-only-2';
create user reader for login reader;
alter role db_datareader add member reader;
go

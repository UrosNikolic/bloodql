-- The lab's made-up shop, with the same rows as shop.sql. @orders is set before this runs.
/*!80000 set session cte_max_recursion_depth = 100000000 */;
/*M! set session max_recursive_iterations = 100000000 */;
set session time_zone = '+00:00';

create table customers (
    id bigint primary key,
    name varchar(200) not null,
    email varchar(200) not null unique,
    country char(2),
    created_at date not null
);
insert into customers
with recursive n(i) as (select 1 union all select i + 1 from n where i < greatest(@orders div 20, 10))
select i, concat('Customer ', i), concat('customer', i, '@example.com'),
    elt(1 + (i * 31) % 7, 'US', 'GB', 'DE', 'NL', 'FR', 'SE', null), date '2024-01-01' + interval (i % 900) day
from n;

create table coupons (code varchar(20) primary key, percent int not null check (percent between 1 and 90));
insert into coupons values ('WINTER10', 10), ('SORRY15', 15), ('WELCOME5', 5);

create table orders (
    id bigint primary key,
    customer_id bigint not null,
    status enum('pending', 'paid', 'shipped', 'refunded', 'cancelled') not null,
    total decimal(12, 2) not null comment 'In US dollars, tax included' check (total >= 0),
    country char(2) not null,
    coupon varchar(20),
    created_at datetime not null,
    key orders_created_at_idx (created_at desc),
    foreign key (customer_id) references customers (id),
    foreign key (coupon) references coupons (code)
) comment 'One row per checkout';
insert into orders
with recursive n(i) as (select 1 union all select i + 1 from n where i < @orders)
select i, 1 + (i * 7919) % greatest(@orders div 20, 10),
    elt(1 + (i * 13) % 7, 'paid', 'paid', 'paid', 'shipped', 'pending', 'refunded', 'cancelled'),
    (499 + (i * 104729) % 24500) / 100.0,
    elt(1 + (i * 17) % 6, 'US', 'GB', 'DE', 'NL', 'FR', 'SE'),
    case i % 9 when 0 then 'WINTER10' when 4 then 'SORRY15' when 7 then 'WELCOME5' end,
    timestamp '2026-12-22 23:59:16' - interval (@orders - i) * 47 second
from n;

create view paid_orders as select * from orders where status = 'paid';

-- One row for every awkward value.
set session sql_mode = '';
create table every_type (
    id int primary key, a_bool tinyint(1), a_tiny tinyint unsigned, a_small smallint, a_medium mediumint, a_big bigint,
    a_huge bigint unsigned, a_float float, a_double double, a_decimal decimal(30, 10), a_char char(5), a_varchar varchar(20),
    a_text text, a_latin varchar(20) character set latin1, a_binary binary(4), a_blob blob, a_date date, a_time time(6),
    a_datetime datetime(6), a_timestamp timestamp null, a_year year, a_bit bit(10), an_enum enum('a', 'b,c', 'd''e'),
    a_set set('x', 'y', 'z'), a_json json, a_point point
);
insert into every_type (id) values (1);
insert into every_type values
    (2, 1, 255, 32767, 8388607, 9223372036854775807, 18446744073709551615, 3.14159, 1.7976931348623157e308, 12345678901234567890.123456789,
     'ab', 'twenty characters ok', 'naïve 日本語 שלום 👩‍👩‍👧', 'café', x'00ff10', x'00ff10', '9999-12-31', '838:59:59', '2026-12-22 23:59:16.123456',
     '2026-12-22 23:59:16', 2155, b'1011', 'b,c', 'x,z', '{"b": 1, "a": [null, true]}', point(1.5, -2)),
    (3, 0, 0, -32768, -8388608, -9223372036854775808, 0, -0.1, -0, -0.5, '', '', '', '', '', '', '0000-00-00', '-00:00:01',
     '0000-00-00 00:00:00', '1970-01-01 00:00:01', 0, 0, 'a', '', 'null', point(0, 0));
analyze table customers, coupons, orders, every_type;

create user reader identified by 'lab-reader';
grant select on shop.* to reader;
create user empty_password identified by '';
grant select on shop.coupons to empty_password;

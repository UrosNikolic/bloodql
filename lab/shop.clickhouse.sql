-- The lab's made-up shop, with the same rows as shop.sql. {orders} is filled in by tools/lab.py.
create table customers (id Int64, name String, email String, country LowCardinality(Nullable(String)), created_at Date) engine = MergeTree order by id;
insert into customers select number + 1 as i, concat('Customer ', toString(i)), concat('customer', toString(i), '@example.com'),
    [toNullable('US'), 'GB', 'DE', 'NL', 'FR', 'SE', null][1 + (i * 31) % 7], toDate('2024-01-01') + i % 900 from numbers(greatest(intDiv({orders}, 20), 10));

create table coupons (code String, percent Int32) engine = MergeTree order by code;
insert into coupons values ('WINTER10', 10), ('SORRY15', 15), ('WELCOME5', 5);

create table orders (
    id Int64, customer_id Int64, status Enum8('pending' = 1, 'paid' = 2, 'shipped' = 3, 'refunded' = 4, 'cancelled' = 5),
    total Decimal(12, 2) comment 'In US dollars, tax included', country LowCardinality(String), coupon Nullable(String), created_at DateTime('UTC')
) engine = MergeTree order by id comment 'One row per checkout';
insert into orders select number + 1 as i, 1 + (i * 7919) % greatest(intDiv({orders}, 20), 10),
    ['paid', 'paid', 'paid', 'shipped', 'pending', 'refunded', 'cancelled'][1 + (i * 13) % 7],
    toDecimal64(499 + (i * 104729) % 24500, 2) / 100, ['US', 'GB', 'DE', 'NL', 'FR', 'SE'][1 + (i * 17) % 6],
    multiIf(i % 9 = 0, 'WINTER10', i % 9 = 4, 'SORRY15', i % 9 = 7, 'WELCOME5', null), toDateTime('2026-12-22 23:59:16', 'UTC') - ({orders} - i) * 47
from numbers({orders});

create view paid_orders as select * from orders where status = 'paid';

create table every_type (
    id Int32, a_bool Nullable(Bool), a_u8 Nullable(UInt8), a_i64 Nullable(Int64), a_u64 Nullable(UInt64), an_i256 Nullable(Int256), a_f32 Nullable(Float32), a_f64 Nullable(Float64),
    a_decimal Nullable(Decimal256(20)), a_string Nullable(String), a_fixed Nullable(FixedString(4)), a_low LowCardinality(Nullable(String)), a_uuid Nullable(UUID), a_date Nullable(Date), a_date32 Nullable(Date32),
    a_time Nullable(DateTime('UTC')), a_time64 Nullable(DateTime64(6, 'UTC')), an_enum Nullable(Enum8('a' = 1, 'b\'c' = 2)), an_ip4 Nullable(IPv4), an_ip6 Nullable(IPv6),
    an_array Array(Nullable(String)), a_map Map(String, Int32), a_tuple Tuple(x Int32, y String), a_nested Nested(k String, v Int32)
) engine = MergeTree order by id;
insert into every_type (id) values (1);
insert into every_type values (2, true, 255, 9223372036854775807, 18446744073709551615, '57896044618658097711785492504343953926634992332820282019728792003956564819967', 3.14159, 1.7976931348623157e308,
    '12345678901234567890.123456789', 'naïve 日本語\ttab\nline \\ \'quote\' 👩‍👩‍👧', 'ab', 'low', 'a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11', '2149-06-06', '2299-12-31',
    '2026-12-22 23:59:16', '2026-12-22 23:59:16.123456', 'b\'c', '10.0.0.1', '2001:db8::1', ['a,b', 'q\'d', null], {'a': 1, 'b': 2}, (1, 'x'), ['k1', 'k2'], [1, 2]),
    (3, false, 0, -9223372036854775808, 0, '-1', nan, -inf, '-0.5', '', '', '', '00000000-0000-0000-0000-000000000000', '1970-01-01', '1900-01-01', '1970-01-01 00:00:00', '1970-01-01 00:00:00', 'a', '0.0.0.0', '::', [], {}, (0, ''), [], []);

create user reader identified by 'lab-reader' settings readonly = 1;
grant select on shop.* to reader;
create user writer identified by 'lab-writer';
grant select, insert, alter on shop.* to writer;

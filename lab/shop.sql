-- The lab's made-up shop. The same size always gives exactly the same rows, on every version.
-- Runs with psql -v orders=10000. What a line ends in says which servers it is for, as in objects.sql.
\set ON_ERROR_STOP on
set time zone 'UTC';
begin;

create type order_status as enum ('pending', 'paid', 'shipped', 'refunded', 'cancelled');

create table customers (
    id bigint primary key,
    name text not null,
    email text not null unique,
    country text,
    created_at date not null
);
insert into customers
select i, 'Customer ' || i, 'customer' || i || '@example.com',
    (array['US', 'GB', 'DE', 'NL', 'FR', 'SE', null])[1 + (i * 31) % 7],
    date '2024-01-01' + (i % 900)::int
from generate_series(1, greatest(:orders / 20, 10)) i;

create table coupons (code text primary key, percent int not null check (percent between 1 and 90));
insert into coupons values ('WINTER10', 10), ('SORRY15', 15), ('WELCOME5', 5);

create table orders (
    id bigint primary key,
    customer_id bigint not null references customers,
    status order_status not null,
    total numeric(12, 2) not null check (total >= 0),
    country text not null,
    coupon text references coupons,
    created_at timestamptz not null
);
comment on table orders is 'One row per checkout';
comment on column orders.total is 'In US dollars, tax included';
insert into orders
select i,
    1 + (i * 7919) % greatest(:orders / 20, 10),
    (array['paid', 'paid', 'paid', 'shipped', 'pending', 'refunded', 'cancelled'])[1 + (i * 13) % 7]::order_status,
    (499 + (i * 104729) % 24500) / 100.0,
    (array['US', 'GB', 'DE', 'NL', 'FR', 'SE'])[1 + (i * 17) % 6],
    case i % 9 when 0 then 'WINTER10' when 4 then 'SORRY15' when 7 then 'WELCOME5' end,
    timestamptz '2026-12-22 23:59:16+00' - (:orders - i) * interval '47 seconds'
from generate_series(1, :orders) i;
create index orders_customer_id_idx on orders (customer_id);
create index orders_created_at_idx on orders (created_at desc);
create index orders_pending_idx on orders (created_at) where status = 'pending';

create view paid_orders as select * from orders where status = 'paid';

-- One row for every awkward value, so types can be compared with what psql prints.
create table every_type (
    id int primary key, a_bool bool, a_smallint smallint, a_bigint bigint, a_real real, a_double double precision,
    a_numeric numeric, a_text text, a_varchar varchar(20), a_char char(5), a_bytea bytea, a_date date, a_time time,
    a_timetz timetz, a_timestamp timestamp, a_timestamptz timestamptz, an_interval interval, a_uuid uuid, a_json json,
    a_jsonb jsonb, an_inet inet, a_cidr cidr, a_macaddr macaddr, a_bit bit varying(16), an_int_array int[],
    a_text_array text[], a_range int4range, a_point point, a_tsvector tsvector, an_xml xml, an_enum order_status
);
insert into every_type (id) values (1);
insert into every_type values
    (2, true, 32767, 9223372036854775807, 3.4028235e38, 1.7976931348623157e308, 12345678901234567890.123456789,
     'naïve 日本語 שלום 👩‍👩‍👧', 'twenty characters ok', 'ab', '\x00ff10', '9999-12-31', '23:59:59.999999',
     '12:00:00+05:30', '2026-12-22 23:59:16.123456', '2026-12-22 23:59:16+00', '1 year 2 mons 3 days 04:05:06',
     'a0eebc99-9c0b-4ef8-bb6d-6bb9bd380a11', '{"b": 1, "a": [null, true]}', '{"b": 1, "a": [null, true]}',
     '2001:db8::1', '10.0.0.0/8', '08:00:2b:01:02:03', B'1011', '{1,null,3}', '{"a,b","quote\"d",null}', '[1,10)',
     '(1.5,-2)', to_tsvector('simple', 'fast database client'), '<a>1</a>', 'shipped'),
    (3, false, -32768, -9223372036854775808, 'NaN', '-Infinity', 'NaN', '', '', '', '', '-infinity', '00:00',
     '00:00+00', 'infinity', '0001-01-01 00:00:00+00', '-1 days', '00000000-0000-0000-0000-000000000000', 'null',
     'null', '127.0.0.1', '0.0.0.0/0', '00:00:00:00:00:00', '', '{}', '{}', 'empty', '(0,0)', '', '', 'pending'); -- since 9.5
     'null', '127.0.0.1', '0.0.0.0/0', '00:00:00:00:00:00', '', '{}', '{}', 'empty', '(0,0)', '', null, 'pending'); -- before 9.5

create role reader login password 'lab-reader';
grant select on all tables in schema public to reader;
commit;
analyze;

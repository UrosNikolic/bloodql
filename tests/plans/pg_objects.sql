--
-- PostgreSQL database dump
--


-- Dumped from database version 19.0
-- Dumped by pg_dump version 19.0

SET statement_timeout = 0;
SET lock_timeout = 0;
SET idle_in_transaction_session_timeout = 0;
SET transaction_timeout = 0;
SET client_encoding = 'UTF8';
SET standard_conforming_strings = on;
SELECT pg_catalog.set_config('search_path', '', false);
SET check_function_bodies = false;
SET xmloption = content;
SET client_min_messages = warning;
SET row_security = off;

--
-- Name: Odd "one; Type: SCHEMA; Schema: -; Owner: postgres
--

CREATE SCHEMA "Odd ""one";


ALTER SCHEMA "Odd ""one" OWNER TO postgres;

--
-- Name: empty_one; Type: SCHEMA; Schema: -; Owner: postgres
--

CREATE SCHEMA empty_one;


ALTER SCHEMA empty_one OWNER TO postgres;

--
-- Name: sales; Type: SCHEMA; Schema: -; Owner: postgres
--

CREATE SCHEMA sales;


ALTER SCHEMA sales OWNER TO postgres;

--
-- Name: SCHEMA sales; Type: COMMENT; Schema: -; Owner: postgres
--

COMMENT ON SCHEMA sales IS 'What we sell';


--
-- Name: plain; Type: COLLATION; Schema: sales; Owner: postgres
--

CREATE COLLATION sales.plain (provider = libc, locale = 'C');


ALTER COLLATION sales.plain OWNER TO postgres;

--
-- Name: postgres_fdw; Type: EXTENSION; Schema: -; Owner: -
--

CREATE EXTENSION IF NOT EXISTS postgres_fdw WITH SCHEMA public;


--
-- Name: EXTENSION postgres_fdw; Type: COMMENT; Schema: -; Owner: 
--

COMMENT ON EXTENSION postgres_fdw IS 'foreign-data wrapper for remote PostgreSQL servers';


--
-- Name: mood; Type: TYPE; Schema: sales; Owner: postgres
--

CREATE TYPE sales.mood AS ENUM (
    'ok',
    'it''s bad'
);


ALTER TYPE sales.mood OWNER TO postgres;

--
-- Name: pair; Type: TYPE; Schema: sales; Owner: postgres
--

CREATE TYPE sales.pair AS (
	a integer,
	b text
);


ALTER TYPE sales.pair OWNER TO postgres;

--
-- Name: positive; Type: DOMAIN; Schema: sales; Owner: postgres
--

CREATE DOMAIN sales.positive AS integer NOT NULL DEFAULT 1
	CONSTRAINT positive_check CHECK ((VALUE > 0));


ALTER DOMAIN sales.positive OWNER TO postgres;

--
-- Name: span; Type: TYPE; Schema: sales; Owner: postgres
--

CREATE TYPE sales.span AS RANGE (
    subtype = integer,
    multirange_type_name = sales.span_multirange
);


ALTER TYPE sales.span OWNER TO postgres;

--
-- Name: add(text); Type: FUNCTION; Schema: sales; Owner: postgres
--

CREATE FUNCTION sales.add(a text) RETURNS text
    LANGUAGE sql
    AS $$select a$$;


ALTER FUNCTION sales.add(a text) OWNER TO postgres;

--
-- Name: add(integer, integer); Type: FUNCTION; Schema: sales; Owner: postgres
--

CREATE FUNCTION sales.add(a integer, b integer DEFAULT 1) RETURNS integer
    LANGUAGE sql IMMUTABLE
    AS $$select a + b$$;


ALTER FUNCTION sales.add(a integer, b integer) OWNER TO postgres;

--
-- Name: touch(); Type: FUNCTION; Schema: sales; Owner: postgres
--

CREATE FUNCTION sales.touch() RETURNS trigger
    LANGUAGE plpgsql
    AS $$begin return new; end$$;


ALTER FUNCTION sales.touch() OWNER TO postgres;

--
-- Name: watch(); Type: FUNCTION; Schema: sales; Owner: postgres
--

CREATE FUNCTION sales.watch() RETURNS event_trigger
    LANGUAGE plpgsql
    AS $$begin end$$;


ALTER FUNCTION sales.watch() OWNER TO postgres;

--
-- Name: work(integer); Type: PROCEDURE; Schema: sales; Owner: postgres
--

CREATE PROCEDURE sales.work(IN x integer)
    LANGUAGE sql
    AS $$select 1$$;


ALTER PROCEDURE sales.work(IN x integer) OWNER TO postgres;

--
-- Name: total(integer); Type: AGGREGATE; Schema: sales; Owner: postgres
--

CREATE AGGREGATE sales.total(integer) (
    SFUNC = int4pl,
    STYPE = integer,
    INITCOND = '0'
);


ALTER AGGREGATE sales.total(integer) OWNER TO postgres;

--
-- Name: @+@; Type: OPERATOR; Schema: sales; Owner: postgres
--

CREATE OPERATOR sales.@+@ (
    FUNCTION = sales.add,
    LEFTARG = integer,
    RIGHTARG = integer
);


ALTER OPERATOR sales.@+@ (integer, integer) OWNER TO postgres;

--
-- Name: book; Type: TEXT SEARCH DICTIONARY; Schema: sales; Owner: postgres
--

CREATE TEXT SEARCH DICTIONARY sales.book (
    TEMPLATE = pg_catalog.simple );


ALTER TEXT SEARCH DICTIONARY sales.book OWNER TO postgres;

--
-- Name: words; Type: TEXT SEARCH CONFIGURATION; Schema: sales; Owner: postgres
--

CREATE TEXT SEARCH CONFIGURATION sales.words (
    PARSER = pg_catalog."default" );

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR asciiword WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR word WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR numword WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR email WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR url WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR host WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR sfloat WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR version WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR hword_numpart WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR hword_part WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR hword_asciipart WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR numhword WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR asciihword WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR hword WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR url_path WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR file WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR "float" WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR "int" WITH simple;

ALTER TEXT SEARCH CONFIGURATION sales.words
    ADD MAPPING FOR uint WITH simple;


ALTER TEXT SEARCH CONFIGURATION sales.words OWNER TO postgres;

--
-- Name: far; Type: SERVER; Schema: -; Owner: postgres
--

CREATE SERVER far FOREIGN DATA WRAPPER postgres_fdw OPTIONS (
    host 'example.invalid'
);


ALTER SERVER far OWNER TO postgres;

SET default_tablespace = '';

SET default_table_access_method = heap;

--
-- Name: Table 日; Type: TABLE; Schema: Odd "one; Owner: postgres
--

CREATE TABLE "Odd ""one"."Table 日" (
    id integer NOT NULL,
    "a ""b" text
);


ALTER TABLE "Odd ""one"."Table 日" OWNER TO postgres;

--
-- Name: away; Type: FOREIGN TABLE; Schema: sales; Owner: postgres
--

CREATE FOREIGN TABLE sales.away (
    id integer
)
SERVER far
OPTIONS (
    table_name 'here'
);


ALTER FOREIGN TABLE sales.away OWNER TO postgres;

--
-- Name: items; Type: TABLE; Schema: sales; Owner: postgres
--

CREATE TABLE sales.items (
    id integer NOT NULL,
    parent text,
    mood sales.mood DEFAULT 'ok'::sales.mood NOT NULL,
    price numeric(10,2),
    twice numeric GENERATED ALWAYS AS ((price * (2)::numeric)) STORED,
    during int4range,
    CONSTRAINT items_price_check CHECK ((price >= (0)::numeric))
);


ALTER TABLE sales.items OWNER TO postgres;

--
-- Name: TABLE items; Type: COMMENT; Schema: sales; Owner: postgres
--

COMMENT ON TABLE sales.items IS 'It''s for sale';


--
-- Name: COLUMN items.price; Type: COMMENT; Schema: sales; Owner: postgres
--

COMMENT ON COLUMN sales.items.price IS 'In US dollars';


--
-- Name: cheap; Type: VIEW; Schema: sales; Owner: postgres
--

CREATE VIEW sales.cheap AS
 SELECT id,
    price
   FROM sales.items
  WHERE (price < (5)::numeric);


ALTER VIEW sales.cheap OWNER TO postgres;

--
-- Name: counted; Type: MATERIALIZED VIEW; Schema: sales; Owner: postgres
--

CREATE MATERIALIZED VIEW sales.counted AS
 SELECT count(*) AS n
   FROM sales.items
  WITH NO DATA;


ALTER MATERIALIZED VIEW sales.counted OWNER TO postgres;

--
-- Name: counter; Type: SEQUENCE; Schema: sales; Owner: postgres
--

CREATE SEQUENCE sales.counter
    START WITH 10
    INCREMENT BY 5
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;


ALTER SEQUENCE sales.counter OWNER TO postgres;

--
-- Name: items_id_seq; Type: SEQUENCE; Schema: sales; Owner: postgres
--

ALTER TABLE sales.items ALTER COLUMN id ADD GENERATED ALWAYS AS IDENTITY (
    SEQUENCE NAME sales.items_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1
);


--
-- Name: parent; Type: TABLE; Schema: sales; Owner: postgres
--

CREATE TABLE sales.parent (
    code text NOT NULL COLLATE pg_catalog."C"
);


ALTER TABLE sales.parent OWNER TO postgres;

--
-- Name: parted; Type: TABLE; Schema: sales; Owner: postgres
--

CREATE TABLE sales.parted (
    id integer,
    day date
)
PARTITION BY RANGE (day);


ALTER TABLE sales.parted OWNER TO postgres;

--
-- Name: parted_2026; Type: TABLE; Schema: sales; Owner: postgres
--

CREATE TABLE sales.parted_2026 (
    id integer,
    day date
);


ALTER TABLE sales.parted_2026 OWNER TO postgres;

--
-- Name: parted_2026; Type: TABLE ATTACH; Schema: sales; Owner: postgres
--

ALTER TABLE ONLY sales.parted ATTACH PARTITION sales.parted_2026 FOR VALUES FROM ('2026-01-01') TO ('2027-01-01');


--
-- Name: Table 日 Table 日_pkey; Type: CONSTRAINT; Schema: Odd "one; Owner: postgres
--

ALTER TABLE ONLY "Odd ""one"."Table 日"
    ADD CONSTRAINT "Table 日_pkey" PRIMARY KEY (id);


--
-- Name: items items_pkey; Type: CONSTRAINT; Schema: sales; Owner: postgres
--

ALTER TABLE ONLY sales.items
    ADD CONSTRAINT items_pkey PRIMARY KEY (id);


--
-- Name: items no_overlap; Type: CONSTRAINT; Schema: sales; Owner: postgres
--

ALTER TABLE ONLY sales.items
    ADD CONSTRAINT no_overlap EXCLUDE USING gist (during WITH &&);


--
-- Name: items one_price; Type: CONSTRAINT; Schema: sales; Owner: postgres
--

ALTER TABLE ONLY sales.items
    ADD CONSTRAINT one_price UNIQUE (parent, price);


--
-- Name: parent parent_pkey; Type: CONSTRAINT; Schema: sales; Owner: postgres
--

ALTER TABLE ONLY sales.parent
    ADD CONSTRAINT parent_pkey PRIMARY KEY (code);


--
-- Name: counted_n_idx; Type: INDEX; Schema: sales; Owner: postgres
--

CREATE UNIQUE INDEX counted_n_idx ON sales.counted USING btree (n);


--
-- Name: items_mood; Type: INDEX; Schema: sales; Owner: postgres
--

CREATE INDEX items_mood ON sales.items USING btree (lower(parent), mood) INCLUDE (price) WHERE (price > (5)::numeric);


--
-- Name: items quiet; Type: RULE; Schema: sales; Owner: postgres
--

CREATE RULE quiet AS
    ON DELETE TO sales.items DO INSTEAD NOTHING;


--
-- Name: items touched; Type: TRIGGER; Schema: sales; Owner: postgres
--

CREATE TRIGGER touched BEFORE UPDATE ON sales.items FOR EACH ROW EXECUTE FUNCTION sales.touch();


--
-- Name: items items_parent_fkey; Type: FK CONSTRAINT; Schema: sales; Owner: postgres
--

ALTER TABLE ONLY sales.items
    ADD CONSTRAINT items_parent_fkey FOREIGN KEY (parent) REFERENCES sales.parent(code) ON DELETE CASCADE;


--
-- Name: items cheap; Type: POLICY; Schema: sales; Owner: postgres
--

CREATE POLICY cheap ON sales.items FOR SELECT USING ((price < (100)::numeric));


--
-- Name: items; Type: ROW SECURITY; Schema: sales; Owner: postgres
--

ALTER TABLE sales.items ENABLE ROW LEVEL SECURITY;

--
-- Name: news; Type: PUBLICATION; Schema: -; Owner: postgres
--

CREATE PUBLICATION news WITH (publish = 'insert, update, delete, truncate');


ALTER PUBLICATION news OWNER TO postgres;

--
-- Name: news parent; Type: PUBLICATION TABLE; Schema: sales; Owner: postgres
--

ALTER PUBLICATION news ADD TABLE ONLY sales.parent;


--
-- Name: SCHEMA sales; Type: ACL; Schema: -; Owner: postgres
--

GRANT USAGE ON SCHEMA sales TO reader;


--
-- Name: TABLE items; Type: ACL; Schema: sales; Owner: postgres
--

GRANT SELECT ON TABLE sales.items TO reader;


--
-- Name: watching; Type: EVENT TRIGGER; Schema: -; Owner: postgres
--

CREATE EVENT TRIGGER watching ON ddl_command_end
   EXECUTE FUNCTION sales.watch();


ALTER EVENT TRIGGER watching OWNER TO postgres;

--
-- PostgreSQL database dump complete
--



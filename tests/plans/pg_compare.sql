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
-- Name: live; Type: SCHEMA; Schema: -; Owner: postgres
--

CREATE SCHEMA live;


ALTER SCHEMA live OWNER TO postgres;

--
-- Name: next; Type: SCHEMA; Schema: -; Owner: postgres
--

CREATE SCHEMA next;


ALTER SCHEMA next OWNER TO postgres;

SET default_tablespace = '';

SET default_table_access_method = heap;

--
-- Name: people; Type: TABLE; Schema: live; Owner: postgres
--

CREATE TABLE live.people (
    id integer NOT NULL,
    name text,
    age integer DEFAULT 18
);


ALTER TABLE live.people OWNER TO postgres;

--
-- Name: names; Type: VIEW; Schema: live; Owner: postgres
--

CREATE VIEW live.names AS
 SELECT name,
    age
   FROM live.people;


ALTER VIEW live.names OWNER TO postgres;

--
-- Name: teams; Type: TABLE; Schema: live; Owner: postgres
--

CREATE TABLE live.teams (
    id integer NOT NULL,
    lead integer
);


ALTER TABLE live.teams OWNER TO postgres;

--
-- Name: people; Type: TABLE; Schema: next; Owner: postgres
--

CREATE TABLE next.people (
    id integer NOT NULL,
    name text NOT NULL,
    age integer DEFAULT 18,
    size integer
);


ALTER TABLE next.people OWNER TO postgres;

--
-- Name: names; Type: VIEW; Schema: next; Owner: postgres
--

CREATE VIEW next.names AS
 SELECT name,
    age
   FROM next.people;


ALTER VIEW next.names OWNER TO postgres;

--
-- Name: teams; Type: TABLE; Schema: next; Owner: postgres
--

CREATE TABLE next.teams (
    id integer NOT NULL,
    lead integer
);


ALTER TABLE next.teams OWNER TO postgres;

--
-- Name: people people_pkey; Type: CONSTRAINT; Schema: live; Owner: postgres
--

ALTER TABLE ONLY live.people
    ADD CONSTRAINT people_pkey PRIMARY KEY (id);


--
-- Name: teams teams_pkey; Type: CONSTRAINT; Schema: live; Owner: postgres
--

ALTER TABLE ONLY live.teams
    ADD CONSTRAINT teams_pkey PRIMARY KEY (id);


--
-- Name: people people_pkey; Type: CONSTRAINT; Schema: next; Owner: postgres
--

ALTER TABLE ONLY next.people
    ADD CONSTRAINT people_pkey PRIMARY KEY (id);


--
-- Name: teams teams_pkey; Type: CONSTRAINT; Schema: next; Owner: postgres
--

ALTER TABLE ONLY next.teams
    ADD CONSTRAINT teams_pkey PRIMARY KEY (id);


--
-- Name: by_name; Type: INDEX; Schema: live; Owner: postgres
--

CREATE INDEX by_name ON live.people USING btree (name);


--
-- Name: by_name; Type: INDEX; Schema: next; Owner: postgres
--

CREATE INDEX by_name ON next.people USING btree (name);


--
-- Name: teams teams_lead_fkey; Type: FK CONSTRAINT; Schema: live; Owner: postgres
--

ALTER TABLE ONLY live.teams
    ADD CONSTRAINT teams_lead_fkey FOREIGN KEY (lead) REFERENCES live.people(id);


--
-- Name: teams teams_lead_fkey; Type: FK CONSTRAINT; Schema: next; Owner: postgres
--

ALTER TABLE ONLY next.teams
    ADD CONSTRAINT teams_lead_fkey FOREIGN KEY (lead) REFERENCES next.people(id);


--
-- PostgreSQL database dump complete
--



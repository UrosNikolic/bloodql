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
-- Name: Main Office; Type: SCHEMA; Schema: -; Owner: postgres
--

CREATE SCHEMA "Main Office";


ALTER SCHEMA "Main Office" OWNER TO postgres;

--
-- Name: Visit State; Type: TYPE; Schema: Main Office; Owner: postgres
--

CREATE TYPE "Main Office"."Visit State" AS ENUM (
    'draft',
    'a long state, with it''s own comma',
    'x1',
    'x2',
    'x3',
    'x4',
    'x5',
    'x6',
    'x7',
    'x8',
    'x9',
    'x10',
    'x11',
    'x12',
    ''
);


ALTER TYPE "Main Office"."Visit State" OWNER TO postgres;

SET default_tablespace = '';

SET default_table_access_method = heap;

--
-- Name: Clinics; Type: TABLE; Schema: Main Office; Owner: postgres
--

CREATE TABLE "Main Office"."Clinics" (
    code text NOT NULL,
    "Full Name" text
);


ALTER TABLE "Main Office"."Clinics" OWNER TO postgres;

--
-- Name: messy; Type: TABLE; Schema: public; Owner: postgres
--

CREATE TABLE public.messy (
    id integer NOT NULL,
    clinic text,
    state "Main Office"."Visit State",
    ok boolean,
    born date,
    seen timestamp(6) without time zone
);


ALTER TABLE public.messy OWNER TO postgres;

--
-- Name: Clinics Clinics_pkey; Type: CONSTRAINT; Schema: Main Office; Owner: postgres
--

ALTER TABLE ONLY "Main Office"."Clinics"
    ADD CONSTRAINT "Clinics_pkey" PRIMARY KEY (code);


--
-- Name: messy messy_pkey; Type: CONSTRAINT; Schema: public; Owner: postgres
--

ALTER TABLE ONLY public.messy
    ADD CONSTRAINT messy_pkey PRIMARY KEY (id);


--
-- Name: messy messy_clinic_fkey; Type: FK CONSTRAINT; Schema: public; Owner: postgres
--

ALTER TABLE ONLY public.messy
    ADD CONSTRAINT messy_clinic_fkey FOREIGN KEY (clinic) REFERENCES "Main Office"."Clinics"(code);


--
-- PostgreSQL database dump complete
--



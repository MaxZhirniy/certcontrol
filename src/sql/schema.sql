\set ON_ERROR_STOP on
BEGIN;
CREATE ROLE certcontrol_owner NOLOGIN NOSUPERUSER NOCREATEDB NOCREATEROLE NOREPLICATION NOBYPASSRLS;
CREATE ROLE certcontrol_operator LOGIN NOSUPERUSER NOCREATEDB NOCREATEROLE NOREPLICATION NOBYPASSRLS CONNECTION LIMIT 4;
ALTER ROLE certcontrol_operator SET search_path = pg_catalog;
ALTER ROLE certcontrol_operator SET statement_timeout = '15s';
ALTER ROLE certcontrol_operator SET lock_timeout = '3s';
ALTER ROLE certcontrol_operator SET idle_in_transaction_session_timeout = '20s';
REVOKE ALL ON DATABASE certcontrol FROM PUBLIC;
GRANT CONNECT ON DATABASE certcontrol TO certcontrol_operator;
REVOKE ALL ON SCHEMA public FROM PUBLIC;
CREATE SCHEMA cc_private AUTHORIZATION certcontrol_owner;
CREATE SCHEMA cc_api AUTHORIZATION certcontrol_owner;
SET ROLE certcontrol_owner;
ALTER DEFAULT PRIVILEGES REVOKE EXECUTE ON FUNCTIONS FROM PUBLIC;
CREATE TABLE cc_private.owners (
    owner_id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    full_name text COLLATE "C" UNIQUE NOT NULL
       CHECK (octet_length(full_name) BETWEEN 1 AND 128 AND btrim(full_name) <> '' AND full_name !~ '[[:cntrl:]]')
);
CREATE TABLE cc_private.issuers (
    issuer_id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    issuer_name text COLLATE "C" UNIQUE NOT NULL
       CHECK (octet_length(issuer_name) BETWEEN 1 AND 128 AND btrim(issuer_name) <> '' AND issuer_name !~ '[[:cntrl:]]')
);
CREATE TABLE cc_private.purposes (
    purpose_id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    purpose_name text COLLATE "C" UNIQUE NOT NULL
       CHECK (octet_length(purpose_name) BETWEEN 1 AND 128 AND btrim(purpose_name) <> '' AND purpose_name !~ '[[:cntrl:]]')
);
CREATE TABLE cc_private.certificates (
    certificate_id bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
    edit_token uuid NOT NULL UNIQUE DEFAULT gen_random_uuid(),
    serial_number text COLLATE "C" NOT NULL CHECK (serial_number ~ '^[1-9A-F][0-9A-F]{0,63}$'),
    owner_id bigint NOT NULL REFERENCES cc_private.owners,
    issuer_id bigint NOT NULL REFERENCES cc_private.issuers,
    purpose_id bigint NOT NULL REFERENCES cc_private.purposes,
    issue_date date NOT NULL CHECK (issue_date >= DATE '0001-01-01'),
    expiration_date date NOT NULL CHECK (expiration_date BETWEEN issue_date AND DATE '9999-12-31'),
    UNIQUE (issuer_id, serial_number)
);
CREATE TABLE cc_private.revocations (
    certificate_id bigint PRIMARY KEY REFERENCES cc_private.certificates ON DELETE CASCADE
);
CREATE INDEX ON cc_private.certificates(expiration_date);
CREATE INDEX ON cc_private.certificates(owner_id, expiration_date);
CREATE INDEX ON cc_private.certificates(purpose_id);
CREATE TYPE cc_private.registry_row AS (
    serial_number text, owner text, issuer text, issue_date date,
    expiration_date date, purpose text, status text, edit_token uuid
);
\ir registry_api.sql
GRANT USAGE ON SCHEMA cc_api TO certcontrol_operator;
GRANT EXECUTE ON ALL FUNCTIONS IN SCHEMA cc_api TO certcontrol_operator;
RESET ROLE;
COMMIT;

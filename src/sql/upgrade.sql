\set ON_ERROR_STOP on
BEGIN;
SET LOCAL ROLE certcontrol_owner;
LOCK TABLE cc_private.certificates IN ACCESS EXCLUSIVE MODE;

SELECT NOT EXISTS (
    SELECT 1 FROM pg_catalog.pg_attribute
    WHERE attrelid = 'cc_private.certificates'::regclass
      AND attname = 'edit_token' AND NOT attisdropped
) AS upgrade_needed \gset

\if :upgrade_needed
ALTER TABLE cc_private.certificates
    ADD COLUMN edit_token uuid NOT NULL UNIQUE DEFAULT gen_random_uuid();
ALTER TYPE cc_private.registry_row ADD ATTRIBUTE edit_token uuid;

DROP FUNCTION cc_api.list_rows(date, text, text, boolean, boolean, integer, integer, bigint);
DROP FUNCTION cc_api.save_record(text, text, text, date, date, text, boolean, text, text);
DROP FUNCTION cc_api.delete_record(text, text);
\ir registry_api.sql
GRANT EXECUTE ON ALL FUNCTIONS IN SCHEMA cc_api TO certcontrol_operator;

DO $$
BEGIN
    IF EXISTS (
        SELECT 1 FROM cc_private.certificates c
        JOIN cc_private.issuers i USING (issuer_id)
        GROUP BY cc_private.trim_field(i.issuer_name) COLLATE "C", c.serial_number
        HAVING count(*) > 1
    ) THEN
        RAISE EXCEPTION 'После удаления пробелов совпадают издатель и серийный номер нескольких сертификатов. Обновление отменено.';
    END IF;
    IF EXISTS (
        SELECT 1 FROM cc_private.owners WHERE cc_private.trim_field(full_name) = ''
        UNION ALL
        SELECT 1 FROM cc_private.issuers WHERE cc_private.trim_field(issuer_name) = ''
        UNION ALL
        SELECT 1 FROM cc_private.purposes WHERE cc_private.trim_field(purpose_name) = ''
    ) THEN
        RAISE EXCEPTION 'В справочнике есть значение только из пробельных символов. Обновление отменено.';
    END IF;
END
$$;

INSERT INTO cc_private.owners(full_name)
SELECT DISTINCT cc_private.trim_field(full_name) FROM cc_private.owners
WHERE full_name <> cc_private.trim_field(full_name)
ON CONFLICT (full_name) DO NOTHING;
UPDATE cc_private.certificates c SET owner_id = target.owner_id
FROM cc_private.owners source
JOIN cc_private.owners target ON target.full_name = cc_private.trim_field(source.full_name)
WHERE c.owner_id = source.owner_id AND source.owner_id <> target.owner_id;
DELETE FROM cc_private.owners WHERE full_name <> cc_private.trim_field(full_name);

INSERT INTO cc_private.issuers(issuer_name)
SELECT DISTINCT cc_private.trim_field(issuer_name) FROM cc_private.issuers
WHERE issuer_name <> cc_private.trim_field(issuer_name)
ON CONFLICT (issuer_name) DO NOTHING;
UPDATE cc_private.certificates c SET issuer_id = target.issuer_id
FROM cc_private.issuers source
JOIN cc_private.issuers target ON target.issuer_name = cc_private.trim_field(source.issuer_name)
WHERE c.issuer_id = source.issuer_id AND source.issuer_id <> target.issuer_id;
DELETE FROM cc_private.issuers WHERE issuer_name <> cc_private.trim_field(issuer_name);

INSERT INTO cc_private.purposes(purpose_name)
SELECT DISTINCT cc_private.trim_field(purpose_name) FROM cc_private.purposes
WHERE purpose_name <> cc_private.trim_field(purpose_name)
ON CONFLICT (purpose_name) DO NOTHING;
UPDATE cc_private.certificates c SET purpose_id = target.purpose_id
FROM cc_private.purposes source
JOIN cc_private.purposes target ON target.purpose_name = cc_private.trim_field(source.purpose_name)
WHERE c.purpose_id = source.purpose_id AND source.purpose_id <> target.purpose_id;
DELETE FROM cc_private.purposes WHERE purpose_name <> cc_private.trim_field(purpose_name);
\endif
COMMIT;

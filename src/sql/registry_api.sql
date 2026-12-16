CREATE OR REPLACE FUNCTION cc_private.trim_field(value text)
RETURNS text
LANGUAGE sql IMMUTABLE STRICT SET search_path = pg_catalog, pg_temp AS $$
    SELECT btrim(value, U&'\0009\000A\000B\000C\000D\001C\001D\001E\001F\0020\0085\00A0\1680\2000\2001\2002\2003\2004\2005\2006\2007\2008\2009\200A\2028\2029\202F\205F\3000')
$$;

CREATE OR REPLACE FUNCTION cc_private.filtered(day date, owner_filter text, status_filter text,
                                    horizon boolean, report boolean)
RETURNS SETOF cc_private.registry_row
LANGUAGE sql STABLE SET search_path = pg_catalog, pg_temp AS $$
    SELECT * FROM (
        SELECT c.serial_number, o.full_name, i.issuer_name, c.issue_date,
               c.expiration_date, p.purpose_name,
               CASE WHEN r.certificate_id IS NOT NULL THEN 'Отозванный'
                    WHEN c.issue_date > day THEN 'Ещё не действует'
                    WHEN c.expiration_date < day THEN 'Истёкший'
                    ELSE 'Действующий' END AS status, c.edit_token
        FROM cc_private.certificates c
        JOIN cc_private.owners o USING (owner_id)
        JOIN cc_private.issuers i USING (issuer_id)
        JOIN cc_private.purposes p USING (purpose_id)
        LEFT JOIN cc_private.revocations r USING (certificate_id)
        WHERE (owner_filter = '' OR o.full_name = owner_filter COLLATE "C")
    ) AS entries
    WHERE (NOT report OR status IN ('Истёкший', 'Отозванный'))
      AND (status_filter = '' OR status_filter = status)
      AND (NOT horizon OR (status = 'Действующий' AND expiration_date <= day + 30))
$$;

CREATE OR REPLACE FUNCTION cc_api.count_rows(day date, owner_filter text, status_filter text, horizon boolean, report boolean)
RETURNS bigint
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = pg_catalog, pg_temp AS $$
    SELECT count(*) FROM cc_private.filtered(day, owner_filter, status_filter, horizon, report)
$$;
CREATE FUNCTION cc_api.list_rows(day date, owner_filter text, status_filter text, horizon boolean,
                                 report boolean, sort_choice integer, page_size integer, start_row bigint)
RETURNS TABLE(serial_number text, owner text, issuer text, issue_date text,
              expiration_date text, purpose text, status text, edit_token uuid)
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = pg_catalog, pg_temp AS $$
    SELECT r.serial_number, r.owner, r.issuer, to_char(r.issue_date, 'YYYY-MM-DD'),
           to_char(r.expiration_date, 'YYYY-MM-DD'), r.purpose, r.status, r.edit_token
    FROM cc_private.filtered(day, owner_filter, status_filter, horizon, report) r
    ORDER BY CASE WHEN sort_choice = 1 THEN r.expiration_date END DESC,
             CASE WHEN sort_choice = 2 THEN r.owner END,
             CASE WHEN sort_choice = 3 THEN r.issue_date END DESC,
             CASE WHEN sort_choice = 4 THEN length(r.serial_number) END,
             CASE WHEN sort_choice = 4 THEN r.serial_number END COLLATE "C",
             CASE WHEN sort_choice <> 4 THEN r.expiration_date END,
             r.issuer COLLATE "C", r.serial_number COLLATE "C"
    LIMIT CASE WHEN page_size IS NULL AND start_row IS NULL THEN NULL
               ELSE least(greatest(coalesce(page_size, 500), 1), 500) END
    OFFSET greatest(coalesce(start_row, 0), 0)
$$;
CREATE OR REPLACE FUNCTION cc_api.owner_summary(day date, owner_filter text)
RETURNS TABLE(status text, amount bigint, soon bigint, closest text)
LANGUAGE sql STABLE SECURITY DEFINER SET search_path = pg_catalog, pg_temp AS $$
    SELECT r.status, count(*),
           count(*) FILTER (WHERE r.status = 'Действующий' AND r.expiration_date <= day + 30),
           to_char(min(r.expiration_date) FILTER (WHERE r.status = 'Действующий'), 'YYYY-MM-DD')
    FROM cc_private.filtered(day, owner_filter, '', false, false) r
    WHERE owner_filter <> ''
    GROUP BY r.status
$$;

CREATE FUNCTION cc_api.save_record(serial text, owner_name text, issuer_label text,
                                    issued date, expires date, purpose_label text, revoked boolean,
                                    expected_token uuid)
RETURNS void
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, pg_temp AS $$
DECLARE
    selected_key bigint;
    selected_owner bigint;
    selected_issuer bigint;
    selected_purpose bigint;
BEGIN
    IF revoked IS NULL THEN
        RAISE EXCEPTION USING ERRCODE = '22023', MESSAGE = 'Incomplete record';
    END IF;
    IF expected_token IS NOT NULL THEN
        SELECT certificate_id INTO selected_key
        FROM cc_private.certificates
        WHERE edit_token = expected_token
        FOR UPDATE;
        IF NOT FOUND THEN
            RAISE EXCEPTION USING ERRCODE = '40001', MESSAGE = 'Stale certificate';
        END IF;
    END IF;

    owner_name := cc_private.trim_field(owner_name);
    issuer_label := cc_private.trim_field(issuer_label);
    purpose_label := cc_private.trim_field(purpose_label);

    INSERT INTO cc_private.owners(full_name) VALUES (owner_name)
        ON CONFLICT (full_name) DO NOTHING;
    SELECT owner_id INTO selected_owner FROM cc_private.owners WHERE full_name = owner_name;
    INSERT INTO cc_private.issuers(issuer_name) VALUES (issuer_label)
        ON CONFLICT (issuer_name) DO NOTHING;
    SELECT issuer_id INTO selected_issuer FROM cc_private.issuers WHERE issuer_name = issuer_label;
    INSERT INTO cc_private.purposes(purpose_name) VALUES (purpose_label)
        ON CONFLICT (purpose_name) DO NOTHING;
    SELECT purpose_id INTO selected_purpose FROM cc_private.purposes WHERE purpose_name = purpose_label;

    IF selected_key IS NULL THEN
        INSERT INTO cc_private.certificates(serial_number, owner_id, issuer_id, issue_date, expiration_date, purpose_id)
        VALUES (serial, selected_owner, selected_issuer, issued, expires, selected_purpose)
        RETURNING certificate_id INTO selected_key;
    ELSE
        UPDATE cc_private.certificates
        SET serial_number = serial, owner_id = selected_owner, issuer_id = selected_issuer,
            issue_date = issued, expiration_date = expires, purpose_id = selected_purpose,
            edit_token = gen_random_uuid()
        WHERE certificate_id = selected_key;
    END IF;
    IF revoked THEN
        INSERT INTO cc_private.revocations VALUES (selected_key) ON CONFLICT DO NOTHING;
    ELSE
        DELETE FROM cc_private.revocations WHERE certificate_id = selected_key;
    END IF;
END
$$;
CREATE FUNCTION cc_api.delete_record(expected_token uuid)
RETURNS void
LANGUAGE plpgsql SECURITY DEFINER SET search_path = pg_catalog, pg_temp AS $$
BEGIN
    DELETE FROM cc_private.certificates WHERE edit_token = expected_token;
    IF NOT FOUND THEN
        RAISE EXCEPTION USING ERRCODE = '40001', MESSAGE = 'Stale certificate';
    END IF;
END
$$;

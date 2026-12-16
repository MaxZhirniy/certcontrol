-- name: begin_snapshot
BEGIN ISOLATION LEVEL REPEATABLE READ READ ONLY
-- name: begin_write
BEGIN
-- name: commit
COMMIT
-- name: rollback
ROLLBACK
-- name: verify_connection
SELECT edit_token FROM cc_api.list_rows(CURRENT_DATE, '', '', false, false, 0, 1, 0)
-- name: count
SELECT cc_api.count_rows($1, $2, $3, $4, $5)
-- name: page
SELECT * FROM cc_api.list_rows($1, $2, $3, $4, $5, $6, $7, $8)
-- name: owner_summary
SELECT * FROM cc_api.owner_summary($1, $2)
-- name: save
SELECT cc_api.save_record($1, $2, $3, $4, $5, $6, $7, $8)
-- name: delete
SELECT cc_api.delete_record($1)
-- name: open_export
DECLARE certcontrol_export NO SCROLL CURSOR FOR
SELECT serial_number, owner, issuer, issue_date, expiration_date, purpose, status
FROM cc_api.list_rows($1, $2, $3, $4, $5, $6, NULL, NULL)
-- name: fetch_export
FETCH FORWARD 500 FROM certcontrol_export

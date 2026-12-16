#!/bin/sh
set -eu
action=${1:-status}
source_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
project=$(dirname -- "$source_dir")
state=${CERTCONTROL_PG_HOME:-"$project/database"}
socket="$state/socket"
data="$state/data"
admin=$(id -un)
server_bin=${CERTCONTROL_PG_BIN:-$(pg_config --bindir)}

case "$state" in /*) ;; *) echo 'Задайте абсолютный путь CERTCONTROL_PG_HOME.' >&2; exit 1 ;; esac
umask 077
mkdir -p -m 700 "$state"
if [ "$(stat -c '%u:%a:%F' "$state")" != "$(id -u):700:directory" ]; then
    echo 'Каталог кластера должен принадлежать текущему пользователю и иметь права 0700.' >&2
    exit 1
fi

start_server() {
    "$server_bin/pg_ctl" -D "$data" -l "$state/postgresql.log" -w start
}
admin_psql() {
    "$server_bin/psql" --no-psqlrc --host="$socket" --username="$admin" --port=5432 --set=ON_ERROR_STOP=1 "$@"
}

case "$action" in
    init)
        if [ -e "$data" ]; then
            echo 'Кластер уже существует. Используйте start или password.' >&2
            exit 1
        fi
        if [ "$admin" = certcontrol_owner ] || [ "$admin" = certcontrol_operator ]; then
            echo 'Выберите отдельную учётную запись ОС для администратора кластера.' >&2
            exit 1
        fi
        mkdir -m 700 "$socket"
        "$server_bin/initdb" -D "$data" --encoding=UTF8 --locale=C --auth-local=peer --auth-host=scram-sha-256
        escaped_path=$(printf '%s' "$socket" | sed "s/'/''/g; s/\\\\/\\\\\\\\/g")
        cat >> "$data/postgresql.conf" <<EOF
listen_addresses = ''
unix_socket_directories = '$escaped_path'
unix_socket_permissions = 0700
password_encryption = 'scram-sha-256'
log_connections = on
log_disconnections = on
log_statement = 'none'
log_error_verbosity = 'terse'
log_min_error_statement = 'panic'
log_parameter_max_length_on_error = 0
EOF
        cat > "$data/pg_hba.conf" <<EOF
local certcontrol certcontrol_operator scram-sha-256
local all "$admin" peer
local all all reject
EOF
        start_server
        trap '"$server_bin/pg_ctl" -D "$data" -m fast stop >/dev/null 2>&1 || :' EXIT
        "$server_bin/createdb" --host="$socket" --username="$admin" --port=5432 certcontrol
        admin_psql --dbname=certcontrol --file="$source_dir/sql/schema.sql"
        admin_psql --dbname=certcontrol --command='\password certcontrol_operator'
        trap - EXIT
        ;;
    start) start_server ;;
    stop) "$server_bin/pg_ctl" -D "$data" -m fast -w stop ;;
    status) "$server_bin/pg_ctl" -D "$data" status ;;
    password) admin_psql --dbname=certcontrol --command='\password certcontrol_operator' ;;
    upgrade) admin_psql --dbname=certcontrol --file="$source_dir/sql/upgrade.sql" ;;
    check)
        result=$(PGREQUIREAUTH=scram-sha-256 "$server_bin/psql" --no-psqlrc --host="$socket" \
            --username=certcontrol_operator --port=5432 --dbname=certcontrol --password \
            --tuples-only --no-align --set=ON_ERROR_STOP=1 --file="$source_dir/sql/check_permissions.sql")
        if [ "$result" != 't|t|t|t|t|t|t|t|t|t|t|t' ]; then
            echo 'Проверка прав оператора не пройдена.' >&2
            exit 1
        fi
        echo 'Проверены 12 ограничений роли и настроек подключения.'
        ;;
    backup)
        if [ "$#" -ne 2 ] || [ -z "$2" ] || [ -e "$2" ] || [ -L "$2" ]; then
            echo 'Укажите имя нового файла резервной копии.' >&2
            exit 1
        fi
        temp=$(mktemp -- "$2.partial.XXXXXX")
        trap 'rm -f -- "$temp"' EXIT
        "$server_bin/pg_dump" --host="$socket" --username="$admin" --port=5432 --format=custom --file="$temp" certcontrol
        ln -- "$temp" "$2"
        ;;
    *) echo 'Допустимые команды: init, start, stop, status, password, upgrade, check, backup.' >&2; exit 2 ;;
esac

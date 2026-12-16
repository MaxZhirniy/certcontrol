#!/bin/sh
set -eu
project=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
db="$project/src/scripts/database.sh"
child=
cleanup() {
    if [ -n "$child" ]; then
        kill "$child" 2>/dev/null || :
        wait "$child" 2>/dev/null || :
    fi
    "$db" stop >/dev/null 2>&1 || :
}
if "$db" status >/dev/null 2>&1; then
    echo 'Кластер уже запущен. Для второго окна используйте docker exec в этом же контейнере.' >&2
    exit 1
fi
if [ -f "$CERTCONTROL_PG_HOME/data/PG_VERSION" ]; then
    "$db" start
else
    "$db" init
fi
trap cleanup EXIT
trap 'exit 143' TERM
trap 'exit 130' INT
cd /exchange
"$project/certcontrol-gui" "$@" &
child=$!
wait "$child"
child=

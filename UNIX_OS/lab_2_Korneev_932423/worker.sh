#!/bin/sh

DIR=${SHARED_DIR:-/shared}
LOCK=$DIR/.lock

ID=$(od -An -N 8 -tx1 /dev/urandom | tr -d ' \n')
[ "${#ID}" -eq 16 ] || exit 1

# Обработчик сигнала отмечает остановку. Цикл сам удаляет свой файл.
stopping=0
trap 'stopping=1' INT TERM HUP

mkdir -p -- "$DIR" || exit 1
create_file() (
    flock -x 9 || exit 1
    i=1
    while :; do
        case $i in
            ?)  name=00$i ;;
            ??) name=0$i ;;
            *)  name=$i ;;
        esac
        [ -e "$DIR/$name" ] || [ -L "$DIR/$name" ] || break
        i=$((i + 1))
    done
    set -C
    printf '%s\n' "$content" > "$DIR/$name" || exit 1
    printf '%s\n' "$name"
) 9>"$LOCK"

# Удаление меняет набор свободных имён, поэтому использует тот же lock.
remove_file() (
    flock -x 9 || exit 1
    rm -f -- "$DIR/$name"
) 9>"$LOCK"

n=0
while [ "$stopping" -eq 0 ]; do
    n=$((n + 1))
    content="$ID $n"

    name=$(create_file) || exit 1
    [ "$stopping" -ne 0 ] || sleep 1
    remove_file || exit 1
    [ "$stopping" -ne 0 ] || sleep 1
done

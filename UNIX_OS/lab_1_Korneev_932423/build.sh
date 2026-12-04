#!/bin/sh
PROG=${0##*/}
E_USAGE=1
E_SOURCE=2
E_NO_OUTPUT=3
E_TYPE=4
E_NO_COMPILER=5
E_COMPILE=6
E_TMPDIR=7
E_COPY=8

WORKDIR=
CHILD=

die() {
    code=$1
    shift
    printf '%s: %s\n' "$PROG" "$*" >&2
    exit "$code"
}

exit_handler() {
    rc=$?
    trap - EXIT
    if [ -n "$CHILD" ]; then
        kill "$CHILD" 2>/dev/null
        wait "$CHILD" 2>/dev/null
        CHILD=
    fi
    if [ -n "$WORKDIR" ] && [ -d "$WORKDIR" ]; then
        rm -rf -- "$WORKDIR"
    fi
    exit "$rc"
}

trap exit_handler EXIT HUP INT QUIT PIPE TERM

run() {
    "$@" &
    CHILD=$!
    wait "$CHILD"
    rc=$?
    CHILD=
    return "$rc"
}

[ $# -eq 1 ] || die "$E_USAGE" "использование: $PROG ИСХОДНЫЙ_ФАЙЛ"

SRC=$1
[ -f "$SRC" ] || die "$E_SOURCE" "файл не найден: $SRC"
[ -r "$SRC" ] || die "$E_SOURCE" "файл недоступен на чтение: $SRC"

SRC_DIR=$(cd -- "$(dirname -- "$SRC")" && pwd) || die "$E_SOURCE" "не удалось определить каталог $SRC"
SRC_NAME=${SRC##*/}
SRC_ABS=$SRC_DIR/$SRC_NAME

case $SRC_NAME in
    *.c)                             LANG_KIND=c ;;
    *.cpp | *.cc | *.cxx | *.C)      LANG_KIND=cxx ;;
    *.tex)                           LANG_KIND=tex ;;
    *) die "$E_TYPE" "неподдерживаемый тип файла: $SRC_NAME (ожидается .c, .cpp, .cc, .cxx или .tex)" ;;
esac

case $LANG_KIND in
    c | cxx)
        OUTPUT=$(sed -n '
            s|^[[:space:]]*//[[:space:]]*Output:[[:space:]]*\(.*\)$|\1|p
            t
            s|^[[:space:]]*/\*[[:space:]]*Output:[[:space:]]*\([^*]*\)\*/[[:space:]]*$|\1|p
        ' "$SRC_ABS" | head -n 1)
        ;;
    tex)
        OUTPUT=$(sed -n 's|^[[:space:]]*%[[:space:]]*Output:[[:space:]]*\(.*\)$|\1|p' "$SRC_ABS" | head -n 1)
        ;;
esac
OUTPUT=$(printf '%s\n' "$OUTPUT" | sed 's/[[:space:]]*$//')
[ -n "$OUTPUT" ] || die "$E_NO_OUTPUT" "в $SRC не найден комментарий 'Output: <имя файла>'"
case $OUTPUT in
    */* | . | .. | "$SRC_NAME") die "$E_NO_OUTPUT" "некорректное имя конечного файла: '$OUTPUT'" ;;
esac
DEST=$SRC_DIR/$OUTPUT
[ ! -d "$DEST" ] || die "$E_COPY" "путь результата является каталогом: $DEST"

case $LANG_KIND in
    c)   COMPILER=${CC:-cc} ;;
    cxx) COMPILER=${CXX:-c++} ;;
    tex) COMPILER=${TEX:-pdflatex} ;;
esac
command -v "$COMPILER" >/dev/null 2>&1 || die "$E_NO_COMPILER" "компилятор не найден: $COMPILER"

TMP_ROOT=${TMPDIR:-/tmp}
case $TMP_ROOT in
    /*) ;;
    *) TMP_ROOT=$PWD/$TMP_ROOT ;;
esac
WORKDIR=$(mktemp -d "$TMP_ROOT/build.XXXXXX") || die "$E_TMPDIR" "не удалось создать временный каталог"

cd -- "$WORKDIR" || die "$E_TMPDIR" "не удалось перейти во временный каталог"
TMPDIR=$WORKDIR
export TMPDIR

case $LANG_KIND in
    c | cxx)
        run "$COMPILER" -Wall -Wextra -O2 -o "$WORKDIR/result" "$SRC_ABS" \
            || die "$E_COMPILE" "ошибка компиляции $SRC"
        ;;
    tex)
        TEXINPUTS=$SRC_DIR:${TEXINPUTS:-}
        export TEXINPUTS
        for pass in 1 2; do
            if ! run "$COMPILER" -interaction=nonstopmode -halt-on-error \
                -jobname=result -output-directory="$WORKDIR" "$SRC_ABS" >/dev/null; then
                [ -f "$WORKDIR/result.log" ] && grep -A 2 '^!' "$WORKDIR/result.log" >&2
                die "$E_COMPILE" "ошибка компиляции $SRC (проход $pass)"
            fi
        done
        mv -- "$WORKDIR/result.pdf" "$WORKDIR/result" \
            || die "$E_COMPILE" "TeX не создал PDF-файл"
        ;;
esac

[ -f "$WORKDIR/result" ] || die "$E_COMPILE" "компилятор не создал конечный файл"

mv -f -- "$WORKDIR/result" "$DEST" \
    || die "$E_COPY" "не удалось записать $DEST"

printf '%s: собран %s\n' "$PROG" "$DEST"
exit 0

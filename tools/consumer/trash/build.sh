#!/bin/sh
set -eu
: "${SIMPLE_PROJECT_ROOT:?Set to an absolute Simple SDK source checkout}"
cd "$(dirname "$0")/../../.."
base=tools/consumer/trash
out=${1:-trash}
gio=
if pkg-config --exists gio-2.0 2>/dev/null; then
    gio="-DWITH_DESKTOP $(pkg-config --cflags --libs gio-2.0)"
elif printf '#include <gio/gio.h>\n' | "${CC:-cc}" -E -x c - >/dev/null 2>&1; then
    gio="-DWITH_DESKTOP -l:libgio-2.0.so.0 -l:libgobject-2.0.so.0 -l:libglib-2.0.so.0"
else
    echo 'GIO headers unavailable. Building private-directory support only.' >&2
fi
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -O2 "$base/files.c" -lcrypto $gio -o "$out.files"
exec "${SIMPLE:-simple}" native-build --source "$base/main.spl" --entry "$base/main.spl" --output "$out"

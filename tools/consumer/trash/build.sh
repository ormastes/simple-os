#!/bin/sh
set -eu
: "${SIMPLE_PROJECT_ROOT:?Set to an absolute Simple SDK source checkout}"
cd "$(dirname "$0")/../../.."
base=tools/consumer/trash
out=${1:-trash}
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -O2 "$base/files.c" -lcrypto -o "$out.files"
exec "${SIMPLE:-simple}" native-build --source "$base/main.spl" --entry "$base/main.spl" --output "$out"

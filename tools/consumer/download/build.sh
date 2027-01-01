#!/bin/sh
set -eu
: "${SIMPLE_PROJECT_ROOT:?Set to an absolute Simple SDK source checkout}"
cd "$(dirname "$0")/../../.."
base=tools/consumer/download
out=${1:-download}
"${CC:-cc}" -Wall -Wextra -Werror -O2 "$base/https.c" -l:libcurl.so.4 -o "$out.https"
exec "${SIMPLE:-simple}" native-build --source "$base/main.spl" --entry "$base/main.spl" --output "$out"

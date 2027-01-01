#!/bin/sh
set -eu
: "${SIMPLE_PROJECT_ROOT:?Set to an absolute Simple SDK source checkout}"
cd "$(dirname "$0")/../.."
entry=tools/consumer/linux.spl
out=${1:-consumer}
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -O2 tools/consumer/scan.c -o "$out.scan"
exec "${SIMPLE:-simple}" native-build --source "$entry" --entry "$entry" --output "${1:-consumer}"

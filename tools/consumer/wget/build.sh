#!/bin/sh
set -eu
: "${SIMPLE_PROJECT_ROOT:?Set to an absolute Simple SDK source checkout}"
cd "$(dirname "$0")/../../.."
out=${1:-wget}
worker=$(dirname -- "$out")/download
case "$(basename -- "$out")" in
    download|download.https) echo 'Use a distinct output name' >&2; exit 2 ;;
esac
if [ ! -e "$worker" ] && [ ! -e "$worker.https" ]; then
    sh tools/consumer/download/build.sh "$worker"
fi
test -x "$worker" && test -x "$worker.https" || { echo 'Incomplete sibling download installation' >&2; exit 1; }
entry=tools/consumer/wget/main.spl
exec "${SIMPLE:-simple}" native-build --source "$entry" --entry "$entry" --output "$out"

#!/bin/sh
set -eu
: "${SIMPLE_PROJECT_ROOT:?Set to an absolute Simple SDK source checkout}"
cd "$(dirname "$0")/../../.."
entry=tools/consumer/process/linux.spl
exec "${SIMPLE:-simple}" native-build --source "$entry" --entry "$entry" --output "${1:-consumer-process}"

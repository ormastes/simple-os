#!/bin/sh
set -eu
: "${SIMPLE_PROJECT_ROOT:?Set to an absolute Simple SDK source checkout}"
cd "$(dirname "$0")/../../.."
base=tools/consumer/torrent
out=${1:-torrent}
pkg-config --atleast-version=2.0 libtorrent-rasterbar
# pkg-config supplies libtorrent ABI and Boost configuration flags.
"${CXX:-c++}" -std=c++17 -Wall -Wextra -O2 "$base/peer.cpp" \
    $(pkg-config --cflags --libs libtorrent-rasterbar) -pthread -o "$out.peer"
exec "${SIMPLE:-simple}" native-build --source "$base/main.spl" --entry "$base/main.spl" --output "$out"

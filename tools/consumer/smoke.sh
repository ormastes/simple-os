#!/bin/sh
set -eu
tool=$1
root=$(mktemp -d)
trap 'rm "$root/a file" "$root/link" "$root/sparse"; rmdir "$root"' EXIT
printf 'abc' > "$root/a file"
ln "$root/a file" "$root/link"
truncate -s 1048576 "$root/sparse"
"$tool" snapshot | awk -v pid="$$" '$1 == pid && $5 > 0 {seen=1} END {exit !seen}'
"$tool" volumes | grep -q 'Avail'
for action in logical usage; do
    expected=$(du -sx -B1 $(if [ "$action" = logical ]; then echo --apparent-size; fi) -- "$root")
    test "$("$tool" "$action" "$root")" = "$expected"
done
digest=ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad
"$tool" verify "$root/a file" "$digest"
expect_status() {
    wanted=$1
    shift
    actual=0
    "$tool" "$@" >/dev/null || actual=$?
    test "$actual" = "$wanted"
}
expect_status 1 verify "$root/sparse" "$digest"
expect_status 3 verify "$root/missing" "$digest"
expect_status 2 verify "$root/a file" short
expect_status 2 unknown

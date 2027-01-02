#!/bin/sh
# Run in an isolated 1024x768 Xvfb session, default GTK scale, no window manager.
set -eu
export GDK_BACKEND=x11 GSK_RENDERER=cairo GTK_A11Y=none
tool=$(realpath "$1")
root=$(mktemp -d)
trap 'rm "$root/data"; rmdir "$root"' EXIT
cd "$root"
printf sample >data
"$tool" --gui &
app=$!
dialog() {
    timeout 6 xdotool search --onlyvisible --sync --name "^$1$" | head -1
}
choose() {
    win=$(dialog 'Simple System Monitor')
    test -n "$win"
    xdotool mousemove --window "$win" "$1" 598 click 1
    sleep 0.4
}
check_table() {
    win=$(dialog 'Simple System Monitor')
    pid=$(xdotool getwindowpid "$win")
    grep -aq "$1" "/proc/$pid/cmdline"
}
check_table 'page 1/'
choose 355
check_table 'sorted by lifetime CPU'
choose 490
check_table 'sorted by RSS'
choose 890
if grep -aq 'page 1/1 ' "/proc/$(xdotool getwindowpid "$(dialog 'Simple System Monitor')")/cmdline"; then
    check_table 'page 1/1 '
else
    check_table 'page 2/'
fi
choose 755
check_table 'page 1/'
choose 220
check_table 'sorted by RSS'
choose 625
xdotool windowfocus "$(dialog 'Scan storage')" key Return
summary=$(dialog 'Storage summary')
test -n "$summary"
pid=$(xdotool getwindowpid "$summary")
grep -aq 'Logical bytes: 6' "/proc/$pid/cmdline"
xdotool windowfocus "$summary" key Return
sleep 0.4
xdotool windowfocus "$(dialog 'Simple System Monitor')" key Escape
wait "$app"

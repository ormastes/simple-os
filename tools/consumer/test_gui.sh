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
for x in 380 530 235 665; do
    win=$(dialog 'Simple System Monitor')
    test -n "$win"
    xdotool mousemove --window "$win" "$x" 448 click 1
    sleep 0.4
done
xdotool windowfocus "$(dialog 'Scan storage')" key Return
summary=$(dialog 'Storage summary')
test -n "$summary"
pid=$(xdotool getwindowpid "$summary")
grep -aq 'Logical bytes: 6' "/proc/$pid/cmdline"
xdotool windowfocus "$summary" key Return
sleep 0.4
xdotool windowfocus "$(dialog 'Simple System Monitor')" key Escape
wait "$app"

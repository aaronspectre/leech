#!/bin/bash
# Runs a command in a private desktop session that nobody sees or hears: a
# hidden 2560x1440 display and, with --audio, a dummy sound card "hidden-sink".
#
#   run.sh [--audio] <command> [args...]
#
# HZ sets the display's refresh rate. Exits with the command's status.
set -eu

here=$(dirname "$(realpath "$0")")

if [ "${1:-}" != --inner ]; then
    [ $# -gt 0 ] || { sed -n '2,7s/^# \{0,1\}//p' "$0" >&2; exit 2; }
    dir=$(mktemp -d)
    trap 'rm -rf "$dir"' EXIT
    mkdir -m 700 "$dir/runtime"
    export XDG_RUNTIME_DIR=$dir/runtime XDG_STATE_HOME=$dir/state XDG_CACHE_HOME=$dir/cache
    export WAYLAND_DISPLAY=leech-hidden SDL_VIDEODRIVER=wayland
    unset DISPLAY PIPEWIRE_REMOTE
    # Services on the private bus are noisy, so the command gets its own copy of our output.
    status=0
    dbus-run-session -- "$0" --inner "$@" 3>&1 4>&2 >/dev/null 2>&1 || status=$?
    exit $status
fi
shift

wait_for() { # <command...>
    for _ in $(seq 100); do
        "$@" && return
        sleep 0.1
    done
    echo "hidden session did not start: $*" >&4
    exit 1
}
has_sink() { pw-cli info hidden-sink | grep -q node.name; }

services=()
trap 'kill "${services[@]}" 2>/dev/null || true; wait' EXIT

mutter --headless --wayland --no-x11 --virtual-monitor "2560x1440@${HZ:-60}" \
    --wayland-display "$WAYLAND_DISPLAY" &
services+=($!)
if [ "$1" = --audio ]; then
    shift
    # The WirePlumber configuration keeps it away from the real sound hardware.
    pipewire -c "$here/pipewire.conf" &
    services+=($!)
    wait_for test -S "$XDG_RUNTIME_DIR/pipewire-0"
    XDG_CONFIG_HOME=$here wireplumber &
    services+=($!)
    wait_for has_sink
fi
wait_for test -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY"

status=0
"$@" >&3 2>&4 || status=$?
exit $status

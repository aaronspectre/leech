#!/bin/bash
# Runs stub_sender and the leech together on this machine.
#
#   simulate.sh <clip> [stub_sender options]                      fullscreen on this desktop
#   simulate.sh --headless <seconds> <clip> [stub_sender options] on a hidden 1440p display
#
# LEECH_ARGS adds leech options, HZ sets the hidden display's refresh rate.
set -eu

usage() {
    sed -n '2,7s/^# \{0,1\}//p' "$0" >&2
    exit 2
}

bin=$(dirname "$0")/../build/linux
port=${PORT:-47800}

run() {
    "$bin/tools/stub_sender/stub_sender" "$@" --port "$port" >&2 &
    stub=$!
    trap 'kill $stub 2>/dev/null || true' EXIT
    until [ -n "$(ss -Hltn "sport = :$port")" ]; do
        kill -0 $stub 2>/dev/null || exit 1
        sleep 0.1
    done
    # shellcheck disable=SC2086
    ${limit:-} "$bin/leech/leech" --host 127.0.0.1 --port "$port" --stats ${LEECH_ARGS:-}
}

case ${1:-} in
    '' | -h | --help) usage ;;
    --inner) # already inside the private session started below
        limit="timeout -s INT $2"
        shift 2
        mutter --headless --wayland --no-x11 --virtual-monitor "2560x1440@${HZ:-60}" \
            --wayland-display leech-sim >/dev/null 2>&1 &
        compositor=$!
        for _ in $(seq 50); do
            [ -S "$XDG_RUNTIME_DIR/leech-sim" ] && break
            sleep 0.1
        done
        status=0
        (run "$@") >&3 2>&4 || status=$?
        kill $compositor
        [ $status = 124 ] && status=0 # stopped by the time limit, as intended
        exit $status
        ;;
    --headless)
        [ $# -ge 3 ] || usage
        shift
        XDG_RUNTIME_DIR=$(mktemp -d)
        trap 'rm -rf "$XDG_RUNTIME_DIR"' EXIT
        export XDG_RUNTIME_DIR WAYLAND_DISPLAY=leech-sim SDL_VIDEODRIVER=wayland
        unset DISPLAY
        # Desktop services started by the private bus are noisy; keep only our output.
        dbus-run-session -- "$0" --inner "$@" 3>&1 4>&2 >/dev/null 2>&1
        ;;
    *) run "$@" ;;
esac

#!/bin/bash
# Runs stub_sender and the leech together on this machine.
#
#   simulate.sh <clip> [stub_sender options]                      fullscreen on this desktop
#   simulate.sh --headless <seconds> <clip> [stub_sender options] on a hidden display, no sound
#
# LEECH_ARGS adds leech options, PORT changes the port, HZ sets the hidden display's refresh rate.
set -eu

here=$(dirname "$(realpath "$0")")
bin=$here/../build/linux
port=${PORT:-47800}
limit=()

case ${1:-} in
    '' | -h | --help)
        sed -n '2,7s/^# \{0,1\}//p' "$0" >&2
        exit 2
        ;;
    --headless)
        [ $# -ge 3 ] || exec "$0"
        shift
        exec "$here/hidden_session/run.sh" "$0" --limit "$@"
        ;;
    --limit) # already inside the hidden session
        limit=(timeout -s INT "$2")
        shift 2
        ;;
esac

"$bin/tools/stub_sender/stub_sender" "$@" --port "$port" >&2 &
stub=$!
trap 'kill $stub 2>/dev/null || true' EXIT
until [ -n "$(ss -Hltn "sport = :$port")" ]; do
    kill -0 $stub 2>/dev/null || exit 1
    sleep 0.1
done

status=0
# shellcheck disable=SC2086
"${limit[@]}" "$bin/leech/leech" --host 127.0.0.1 --port "$port" --stats ${LEECH_ARGS:-} || status=$?
[ ${#limit[@]} -gt 0 ] && [ $status = 124 ] && status=0 # stopped by the time limit, as intended
exit $status

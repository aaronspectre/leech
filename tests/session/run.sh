#!/bin/bash
# run.sh <build dir> <clip> keys|audio
#
# Runs the leech against stub_sender in a hidden session, with a real
# compositor and a real PipeWire. Exits with 77 (skipped) if tools are missing.
set -eu
here=$(dirname "$(realpath "$0")")

if [ "$1" != --inner ]; then
    for tool in mutter dbus-run-session pipewire wireplumber pw-record pw-cli ss python3; do
        command -v $tool >/dev/null || { echo "skipped: no $tool"; exit 77; }
    done
    python3 -c 'from gi.repository import Gio' 2>/dev/null || { echo "skipped: no python3-gobject"; exit 77; }
    [ "$3" = audio ] && audio=--audio || audio=
    # shellcheck disable=SC2086
    exec "$here/../../tools/hidden_session/run.sh" $audio "$0" --inner "$@"
fi
shift
build=$1 clip=$2 mode=$3
[ "$mode" = audio ] && port=${PORT:-47891} || port=${PORT:-47890}
out=$XDG_RUNTIME_DIR/out
mkdir "$out"

"$build/tools/stub_sender/stub_sender" "$clip" --port $port --audio tone --audio-ppm 2000 2>"$out/stub" &
stub=$!
trap 'kill $stub 2>/dev/null || true' EXIT
until [ -n "$(ss -Hltn "sport = :$port")" ]; do sleep 0.1; done
timeout -s INT 10 "$build/leech/leech" --host 127.0.0.1 --port $port --stats >"$out/stats" 2>"$out/log" &
leech=$!
until grep -q streaming "$out/stub" || ! kill -0 $leech 2>/dev/null; do sleep 0.1; done
grep -q 'cannot decode\|no VAAPI\|not drawn by a GPU' "$out/log" && { cat "$out/log"; exit 77; }

if [ "$mode" = keys ]; then
    sleep 1
    python3 -I "$here/press_keys.py"
    status=0
    wait $leech || status=$?
    [ $status = 0 ] || { echo "the quit hotkey did not work (status $status)"; cat "$out/log"; exit 1; }
    python3 -I "$here/check_keys.py" "$out/stub"
else
    sleep 1
    timeout -s INT 7 pw-record --target hidden-sink -P '{ stream.capture.sink = true }' \
        --format s16 --rate 48000 --channels 2 "$out/recording.wav" || true
    wait $leech || true
    python3 -I "$here/check_audio.py" "$out/recording.wav" "$out/stats"
    python3 -I "$here/check_stats.py" "$out/stats"
fi

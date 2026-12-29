#!/bin/sh
# Makes 2560x1440 clips for stub_sender: no frame reordering, one keyframe.
# HEVC clips are skipped if this FFmpeg build has no HEVC software encoder.
set -eu

out=${1:?usage: make_test_clips.sh <output-dir> [fps] [seconds]}
fps=${2:-60}
seconds=${3:-10}
mkdir -p "$out"

tags="-colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv"

# encode <8|10> <output file> <encoder options...>
encode() {
    depth=$1 file=$2
    shift 2
    [ "$depth" = 10 ] && format=yuv420p10le || format=yuv420p
    # shellcheck disable=SC2086
    ffmpeg -hide_banner -loglevel error -y \
        -f lavfi -i "testsrc2=size=2560x1440:rate=$fps,format=gbrp" -t "$seconds" \
        -vf "scale=out_color_matrix=bt709:out_range=tv,format=$format" $tags "$@" "$out/$file"
    echo "$out/$file"
}

for depth in 8 10; do
    encode $depth "av1_$depth.ivf" -c:v libsvtav1 -preset 10 -crf 24 -g 99999 \
        -svtav1-params pred-struct=1 2>/dev/null &
    if ffmpeg -hide_banner -encoders 2>/dev/null | grep -q libx265; then
        encode $depth "hevc_$depth.hevc" -c:v libx265 -preset fast -crf 20 -tune zerolatency \
            -x265-params keyint=-1:log-level=error &
    fi
done
wait

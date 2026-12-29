#!/bin/sh
# make_bars.sh <ffmpeg> <8|10> <output.ivf>: the picture render_test.cpp expects.
set -eu
ffmpeg=$1 depth=$2 out=$3

"$ffmpeg" -hide_banner -encoders 2>/dev/null | grep -q libsvtav1 || exit 77
[ "$depth" = 10 ] && format=yuv420p10le || format=yuv420p

graph= inputs= n=0
for color in FF0000 00FF00 0000FF FFFFFF 000000 808080 C86432 1EB4DC; do
    graph="$graph color=c=0x$color:s=320x1200:r=60,format=gbrp[c$n];"
    inputs="$inputs[c$n]"
    n=$((n + 1))
done
graph="$graph $inputs hstack=8[bars]; color=c=0xC86432:s=2560x240:r=60,format=gbrp[floor];
       [bars][floor]vstack,scale=out_color_matrix=bt709:out_range=tv,format=$format"

exec "$ffmpeg" -hide_banner -loglevel error -y -filter_complex "$graph" -frames:v 3 \
    -colorspace bt709 -color_primaries bt709 -color_trc bt709 -color_range tv \
    -c:v libsvtav1 -preset 10 -crf 10 -svtav1-params pred-struct=1 "$out"

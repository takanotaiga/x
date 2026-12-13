#!/usr/bin/env bash
# Prepare an H.264 benchmark copy without changing its decoded video or cadence.
set -euo pipefail
if [[ $# != 2 || $2 != *.mp4 || -e "$2" ]]; then
    echo "usage: bash strip_demo.sh SOURCE NEW_OUTPUT.mp4" >&2
    exit 2
fi
src=$1
dst=$2
tmp=$(mktemp -d "$(dirname -- "$dst")/.x-demo.XXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
# MPEG-TS carries the coded video but drops MP4 track side boxes, such
# as the ambient-viewing-environment tag. The SEI filter drops H.264
# supplemental metadata; the frame/timing comparison below is fail-closed.
ffmpeg -nostdin -v error -i "$src" -map 0:v:0 -c:v copy \
    -bsf:v filter_units=remove_types=6 -map_metadata -1 -map_metadata:s:v -1 \
    -map_chapters -1 -f mpegts "$tmp/video.ts"
ffmpeg -nostdin -v error -i "$tmp/video.ts" -map 0:v:0 -c:v copy \
    -map_metadata -1 -map_metadata:s:v -1 -map_chapters -1 \
    -metadata creation_time= -metadata:s:v handler_name= -metadata:s:v vendor_id= \
    -fflags +bitexact -movflags +faststart "$tmp/demo.mp4"
for kind in source output; do
    input=$src
    [[ $kind != output ]] || input=$tmp/demo.mp4
    ffmpeg -nostdin -v error -threads 2 -i "$input" -map 0:v:0 \
        -c:v rawvideo -threads 2 -f framemd5 - > "$tmp/$kind.framemd5"
done
cmp "$tmp/source.framemd5" "$tmp/output.framemd5"
mv -n -- "$tmp/demo.mp4" "$dst"
test ! -e "$tmp/demo.mp4"

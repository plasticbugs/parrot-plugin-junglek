#!/bin/sh
# test/jk/compare.sh -- the board (src/jk.c, src/jkvid.c, src/jksnd.c)
# against MAME 0.288, frame by frame: RAM, video registers, collision
# registers, both CPUs' registers, the palette, the pictures, the sound,
# and the AYs' writes with their machine times.
#
#   JK_ROMS=<your junglek.zip> TMPDIR=<scratch> sh test/jk/compare.sh [FRAMES] [SCRIPT] [NAME]
#
# MAME runs headless (tools/mame-compare/mame-dump.sh). The zip is read
# where it is and copied only into MAME's temporary rompath; nothing goes
# in the repo. NAME (default "attract") names the run's folder in $TMPDIR.
# The board is built as the cart builds it, with the idle loops skipped,
# for everything but the AY writes, and again without (-DJK_NO_IDLE) for
# them: the skipped rounds of the sound CPU's idle loop write the same
# values to an AY over and over, and those writes aren't made.
set -e
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
: "${JK_ROMS:?JK_ROMS is your MAME junglek.zip}"
: "${TMPDIR:?TMPDIR is a scratch folder}"
frames=${1:-3600}
script=${2:-}
name=${3:-attract}
out=$TMPDIR/jk-compare/$name
mkdir -p "$out/mame" "$out/model" "$out/noidle"
build() {
    cc -std=c11 -O2 -Wall -Wextra -DJK_TAPS -DZ80_COMPACT=1 "$@" -I"$repo/src" -I"$repo/lib" -I"$repo/tools/mame-compare" \
        "$here/jkhost.c" "$repo/src/jk.c" "$repo/src/jkvid.c" "$repo/src/jksnd.c" "$repo/lib/ay8910/ay8910.c" -lm
}
build -o "$out/jkhost"
build -DJK_NO_IDLE -o "$out/jkhost-noidle"
if [ ! -f "$out/mame/mame.dump" ] || [ "${JK_REDUMP:-}" ]; then
    sh "$repo/tools/mame-compare/mame-dump.sh" "$here/junglek.desc" "$out/mame" -roms "$JK_ROMS" \
        -frames "$frames" -pixevery 60 ${script:+-script "$script"} -wav "$out/mame/mame.wav"
fi
JK_SOUND=1 "$out/jkhost" "$JK_ROMS" "$out/model" "$frames" 60 $script
"$out/jkhost-noidle" "$JK_ROMS" "$out/noidle" "$frames" 0 $script
status=0
echo "== the board as the cart runs it"
python3 "$repo/tools/mame-compare/compare.py" "$here/junglek.desc" "$out/mame/mame.dump" "$out/model/model.dump" \
    "$out/mame/mame.pix" "$out/model/model.pix" ${JK_COMPARE_OPTS:-} || status=1
echo "== the sound: the cart's samples (before the high-pass) against MAME's"
rate=$(python3 -c 'print(100 * 3579545 / 60359)')
# (the attract mode is silent: samplecmp has nothing to line up, so a
# run silent in MAME after the high-pass needs the same of the cart)
if python3 "$here/silent.py" "$out/mame/mame.wav" "$out/model/model.f32@$rate"; then
    :
else
    case $? in
    2) python3 "$repo/tools/samplecmp.py" "$out/mame/mame.wav" "$out/model/model.f32@$rate" \
           --min-corr 0.99 ${JK_SAMPLECMP_OPTS:-} || status=1 ;;
    *) status=1 ;;
    esac
fi
echo "== without the idle loops skipped: the AYs' writes and their times"
python3 "$repo/tools/mame-compare/compare.py" "$here/junglek.desc" "$out/mame/mame.dump" "$out/noidle/model.dump" \
    --taps "$out/mame/mame.taps" "$out/noidle/model.taps" | tail -2 || status=1
rm -f "$out/noidle/model.taps"
exit $status

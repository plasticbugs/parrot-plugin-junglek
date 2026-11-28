#!/bin/sh
# test/jk/compare.sh -- the board (src/jk.c, src/jkvid.c) against MAME 0.288,
# frame by frame: RAM, video registers, collision registers, both CPUs'
# registers, the palette, the pictures and the AYs' writes.
#
#   JK_ROMS=<your junglek.zip> TMPDIR=<scratch> sh test/jk/compare.sh [FRAMES] [SCRIPT] [NAME]
#
# MAME runs headless (tools/mame-compare/mame-dump.sh). The zip is read
# where it is and copied only into MAME's temporary rompath; nothing goes
# in the repo. NAME (default "attract") names the run's folder in $TMPDIR.
set -e
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
: "${JK_ROMS:?JK_ROMS is your MAME junglek.zip}"
: "${TMPDIR:?TMPDIR is a scratch folder}"
frames=${1:-3600}
script=${2:-}
name=${3:-attract}
out=$TMPDIR/jk-compare/$name
mkdir -p "$out/mame" "$out/model"
cc -std=c11 -O2 -Wall -Wextra -DJK_TAPS -I"$repo/src" -I"$repo/lib" -I"$repo/tools/mame-compare" \
    "$here/jkhost.c" "$repo/src/jk.c" "$repo/src/jkvid.c" "$repo/src/jksnd.c" "$repo/lib/ay8910/ay8910.c" -o "$out/jkhost" -lm
if [ ! -f "$out/mame/mame.dump" ] || [ "${JK_REDUMP:-}" ]; then
    sh "$repo/tools/mame-compare/mame-dump.sh" "$here/junglek.desc" "$out/mame" -roms "$JK_ROMS" \
        -frames "$frames" -pixevery 60 ${script:+-script "$script"} -wav "$out/mame/mame.wav"
fi
JK_SOUND=1 "$out/jkhost" "$JK_ROMS" "$out/model" "$frames" 60 $script
python3 "$repo/tools/mame-compare/compare.py" "$here/junglek.desc" "$out/mame/mame.dump" "$out/model/model.dump" \
    "$out/mame/mame.pix" "$out/model/model.pix" --taps "$out/mame/mame.taps" "$out/model/model.taps" ${JK_COMPARE_OPTS:-}
# the sound: the cart's samples (before the high-pass) against MAME's
python3 "$repo/tools/samplecmp.py" "$out/mame/mame.wav" "$out/model/model.f32@$(python3 -c 'print(100*3579545/60359)')" ${JK_SAMPLECMP_OPTS:-}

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
# JK_DSW="D1 D2 D3" sets the DIP switches (DSW1 DSW2 DSW3 in hex, as the
# board reads them; MAME's defaults are 3f 00 ff): the model gets them in
# its environment, MAME through a cfg file, as if set in its menu.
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
cfg=
if [ -n "${JK_DSW:-}" ]; then
    # shellcheck disable=SC2086
    set -- $JK_DSW
    d1=$((0x$1)) d2=$((0x$2)) d3=$((0x$3))
    # each switch as MAME's cfg keeps a change made in its menu: mask, MAME's default, the value
    cfg=$out/junglek.cfg
    {
        echo '<?xml version="1.0"?>'
        echo '<mameconfig version="10"><system name="junglek"><input>'
        for f in "DSW1 3 3" "DSW1 4 4" "DSW1 24 24" "DSW1 32 32" "DSW1 64 0" "DSW1 128 0" "DSW2 15 0" "DSW2 240 0" \
                 "DSW3 3 3" "DSW3 4 4" "DSW3 8 8" "DSW3 16 16" "DSW3 32 32" "DSW3 64 64" "DSW3 128 128"; do
            # shellcheck disable=SC2086
            set -- $f
            case $1 in DSW1) v=$d1 ;; DSW2) v=$d2 ;; *) v=$d3 ;; esac
            echo "<port tag=\":$1\" type=\"DIPSWITCH\" mask=\"$2\" defvalue=\"$3\" value=\"$((v & $2))\" />"
        done
        echo '</input></system></mameconfig>'
    } > "$cfg"
fi
# MAME's dump is kept for the next run, stamped with the switches it was
# made with (mame/dsw.txt): a run with other switches makes it again
dsw=${JK_DSW:-default}
if [ ! -f "$out/mame/mame.dump" ] || [ "${JK_REDUMP:-}" ] || [ "$(cat "$out/mame/dsw.txt" 2>/dev/null)" != "$dsw" ]; then
    rm -f "$out/mame/dsw.txt"
    sh "$repo/tools/mame-compare/mame-dump.sh" "$here/junglek.desc" "$out/mame" -roms "$JK_ROMS" \
        -frames "$frames" -pixevery 60 ${script:+-script "$script"} -wav "$out/mame/mame.wav" ${cfg:+-cfg "$cfg"}
    echo "$dsw" > "$out/mame/dsw.txt"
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

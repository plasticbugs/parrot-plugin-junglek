#!/bin/sh
# test/bench-host.sh ZIP SCRIPT [LISTS] -- test/bench.c on the Mac: each
# list's numbers, a line each ("LIST CYCLES BANDS CHANGED FRAME
# SOUND_CYCLES DAC_EVENTS AY_WRITES BYTES": the Z80 cycles run, both CPUs', then
# the sound CPU's alone; BYTES the picture's sent to the console), for fitting jkcart.h's cost model to
# tools/armcount's --each counts of the same lists.
set -e
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/.." && pwd)
out=${TMPDIR:-/tmp}/jk-bench-host
cc -std=c11 -O2 -DBENCH_HOST -DZ80_NO_TRACE -DZ80_COMPACT=1 -I"$repo/src" -I"$repo/lib" \
    -I"$repo/sdk/firmware/revc/sdk" -I"$repo/sdk/firmware/revc/sdplayer" \
    "$here/bench.c" "$repo/src/jkcart.c" "$repo/src/jk.c" "$repo/src/jkvid.c" "$repo/src/jksnd.c" \
    "$repo/lib/ay8910/ay8910.c" "$repo/lib/arcade/arclist.c" "$repo/lib/arcade/arcdac.c" \
    "$repo/lib/arcade/arcscreen.c" "$repo/lib/arcade/arcroms.c" "$repo/lib/scalen/scalen.c" \
    "$repo/lib/scalen/scfit.c" "$repo/sdk/firmware/revc/sdk/cvscale.c" "$repo/sdk/firmware/revc/sdk/swzip.c" \
    -lm -Wl,-dead_strip -o "$out"   # (arc_roms_load, which the bench never calls, wants the card)
BENCH_LISTS=${3:-7000} "$out" "$1" "$2"

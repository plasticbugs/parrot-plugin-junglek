#!/bin/sh
# selftest.sh -- tools/mame-compare without MAME or ROMs (README.md "The self-test").
#
# 1. dump.lua runs in a fake MAME (selftest/fake_mame.lua, on the kit's own
#    Lua) and model.c writes the same made-up board with mame_compare.h: the
#    dumps, pictures and write logs must be the same bytes.
# 2. compare.py passes them, and catches each kind of difference model.c can
#    put in (or lets it pass, for a one-frame glitch and the registers).
# 3. The same with the video parts (selftest/video.desc): save-state items,
#    a palette, and an image rebuilt from a tap's writes; dump.lua on a MAME
#    without register_frame_done; and a check that the fake MAME, as MAME
#    does, drops the taps and notifiers a script doesn't keep.
# 4. pix2png.py turns the pictures into PNGs.
# 5. mame-dump.sh, with a stand-in `mame` that writes down how it was run,
#    passes every headless flag and a time limit, and copies the zip in.
#
# Everything goes in a temporary folder. Exit status 1 on the first failure.
set -e
here=$(cd "$(dirname "$0")" && pwd)
kit=$(cd "$here/../.." && pwd)
work=$(mktemp -d "${TMPDIR:-/tmp}/mame-compare-selftest.XXXXXX")
trap 'rm -rf "$work"' EXIT
st=$here/selftest
desc=$st/selftest.desc
fails=0
fail() { echo "FAIL: $*"; fails=$((fails + 1)); }
ok() { echo "ok: $*"; }

# ---- the two sides
cc -std=c11 -O1 -Wall -Wextra -Werror -I"$here" -o "$work/model" "$st/model.c"
mkdir "$work/lua"
for f in "$kit"/lua/vendor/lua-5.4.8/*.c; do
    cc -std=c11 -O1 -Wall -Wextra -Werror -c "$f" -o "$work/lua/$(basename "$f" .c).o"
done
cc -std=c11 -O1 -Wall -Wextra -Werror -I"$kit/lua/vendor/lua-5.4.8" -o "$work/lua_host" "$st/lua_host.c" "$work"/lua/*.o -lm

printf '3 in0 01\n5 in0 03\n7 :IN0 80\n9 in0 00\n' > "$work/script.txt"
run_mame() {    # run_mame OUTDIR DESC (FAKE_MODE from the environment)
    mkdir -p "$1"
    MC_DESC="$2" MC_OUT="$1" MC_SCRIPT="$work/script.txt" MC_FRAMES= MC_PIXEVERY= \
        "$work/lua_host" "$st/fake_mame.lua" "$here/dump.lua" > "$1/lua.log" 2>&1 || { cat "$1/lua.log"; return 1; }
}
run_mame "$work/a" "$desc" || fail "dump.lua in the fake MAME"
"$work/model" "$work/a" -script "$work/script.txt"
same=1
for x in dump pix taps; do
    cmp -s "$work/a/mame.$x" "$work/a/model.$x" || { fail "dump.lua's and mame_compare.h's .$x differ"; same=0; }
done
[ $same = 0 ] || ok "dump.lua (fake MAME) and mame_compare.h wrote the same dump, pictures and writes"
[ "$(cat "$work/a/mame.done")" = "frames 12" ] && ok "mame.done says 12 frames" || fail "mame.done: $(cat "$work/a/mame.done")"
n=$(wc -l < "$work/a/mame.taps" | tr -d ' ')
[ "$n" = 48 ] && ok "the tap logged its 48 writes and none outside it or after exit" || fail "the tap logged $n writes, not 48"

# frames numbered by machine time instead (frames_by_time): the same
{ cat "$desc"; echo "frames_by_time 1"; } > "$work/bytime.desc"
run_mame "$work/t" "$work/bytime.desc" || fail "dump.lua with frames_by_time"
cmp -s "$work/a/mame.dump" "$work/t/mame.dump" && ok "frames_by_time numbers the frames the same" || fail "frames_by_time"

# ---- compare.py: what passes and what fails (cdesc, the run ca and the
# model's options mextra: selftest.desc first, then the video parts)
cdesc=$desc; ca=$work/a; mextra=
cmpy() { python3 -I "$here/compare.py" "$cdesc" "$ca/mame.dump" "$work/b/model.dump" "$ca/mame.pix" "$work/b/model.pix" \
    --taps "$ca/mame.taps" "$work/b/model.taps" "$@"; }
expect() {      # expect STATUS WHAT TEXT MODEL-OPTIONS... [-- COMPARE-OPTIONS...]
    want=$1; what=$2; text=$3; shift 3
    mo=; co=; side=m
    for x in "$@"; do
        if [ "$x" = -- ]; then side=c; elif [ $side = m ]; then mo="$mo $x"; else co="$co $x"; fi
    done
    rm -rf "$work/b"; mkdir "$work/b"
    # shellcheck disable=SC2086
    "$work/model" "$work/b" -script "$work/script.txt" $mextra $mo
    # shellcheck disable=SC2086
    set +e; cmpy $co > "$work/out.txt" 2>&1; got=$?; set -e
    if [ $got != "$want" ]; then fail "$what: exit $got, want $want"; cat "$work/out.txt"; return; fi
    if [ -n "$text" ] && ! grep -qF "$text" "$work/out.txt"; then fail "$what: no \"$text\""; cat "$work/out.txt"; return; fi
    ok "$what (exit $got)"
}
expect 0 "the same run" "12/12 frames identical"
expect 0 "a one-frame glitch passes" "first difference frame 6 at 0040 (" -glitch 6
expect 1 "a difference two frames running fails" "first lasting difference frame 6 at 0040" -lasting 6
expect 1 "three bytes in a frame fail" "first lasting difference frame 5 at 0010" -burst 5
expect 0 "a register difference is shown" "first difference frame 4 at byte 1 (10 vs 11) [PC]" -reg 4
expect 1 "a register difference fails with --strict" "[PC]" -reg 4 -- --strict
expect 1 "a picture difference fails" "first difference 8 at 5,0" -pixel 8
expect 1 "a write's data fails" "write 7 differs" -tapdata 7
expect 1 "a write's time fails" "by 3.000 us" -taptime 9
expect 0 "a write's time within --slack-us passes" "by 3.000 us" -taptime 9 -- --slack-us 3
expect 1 "inputs applied before their frame fail (the pitfall)" "first lasting difference frame 3 at 0000" -early
expect 0 "--from skips the early frames" "frames compared: 6 (7..12)" -glitch 3 -- --from 7
expect 0 "--rebuild compares an image made from each log" "sound writes         12/12 frames identical" -- --rebuild sound 0x4000 0x4003
expect 1 "--rebuild shows a wrong write's data for the frame it lasts (the log fails it)" \
    "sound writes         11/12 frames identical, first difference frame 2 at 4002 (18 vs 19)" -tapdata 7 -- --rebuild sound 0x4000 0x4003

# ---- the video parts: save-state items, a palette, an image rebuilt from a tap
cat "$desc" "$st/video.desc" > "$work/video.desc"
run_mame "$work/v" "$work/video.desc" || fail "dump.lua with the video parts"
"$work/model" "$work/v" -script "$work/script.txt" -video
same=1
for x in dump pix taps; do
    cmp -s "$work/v/mame.$x" "$work/v/model.$x" || { fail "with the video parts, dump.lua's and mame_compare.h's .$x differ"; same=0; }
done
[ $same = 0 ] || ok "items, palettes and a rebuilt image: dump.lua (fake MAME) and mame_compare.h wrote the same bytes"
python3 -I - "$here" "$work/video.desc" "$work/v/mame.dump" "$work/v/mame.taps" <<'PY' && ok "the rebuilt part is compare.py's --rebuild of the same log, every frame" || fail "the rebuilt part and --rebuild differ"
import sys
sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv[1])
import compare
d = compare.parse_desc(sys.argv[2])
rec = 8 + sum(p['size'] for p in d['parts'])
dump = compare.frames(sys.argv[3], d['magic'].encode(), rec)
off = sum(p['size'] for p in d['parts'][:-1])          # (background is the last part)
img = compare.rebuild(compare.taps(sys.argv[4]), 'bg', 0xC000, 0xC03F, 0x55, max(dump))
sys.exit(0 if all(dump[f][off:off + 64] == img[f] for f in dump) else 1)
PY
FAKE_MODE=notifier run_mame "$work/n" "$work/video.desc" || fail "dump.lua without register_frame_done"
cmp -s "$work/v/mame.dump" "$work/n/mame.dump" && ok "without register_frame_done, dump.lua keeps a frame notifier: the same dump" ||
    fail "dump.lua with a frame notifier"
gc=$(FAKE_MODE=gc "$work/lua_host" "$st/fake_mame.lua" "$st/gc_check.lua" 2>&1)
[ "$gc" = "gc: kept tap 36, kept notifier 12, dropped tap 3, dropped notifier 1" ] &&
    ok "the fake MAME drops a tap and a notifier nothing keeps, as MAME does" || fail "the fake's collector: $gc"
cdesc=$work/video.desc; ca=$work/v; mextra=-video
expect 0 "the video parts, the same run" "background           12/12 frames identical"
expect 1 "a pen two frames running fails" "first lasting difference frame 5 at pen 2 (905007 vs 915007)" -pen 5
expect 0 "an item's entry in one frame passes" "first difference frame 6 at entry 2 (0DD6 vs 0CD6)" -entry 6
expect 1 "a wrong background write shows in the rebuilt image" "first lasting difference frame 3 at C027 (57 vs 47)" -bgdata 7
sed 's/item "words" : 0\/m_words 1 3 2/item "words" : 0\/m_words 1 3/' "$work/video.desc" > "$work/badsize.desc"
set +e; run_mame "$work/e" "$work/badsize.desc" > /dev/null; set -e
grep -qF 'm_words on : is 2 bytes an entry: item "words" : 0/m_words 1 3 2' "$work/e/lua.log" &&
    ok "an item of the wrong entry size says the line to write" || { fail "an item's size"; cat "$work/e/lua.log"; }
cdesc=$desc; ca=$work/a; mextra=

# ---- tapcheck.py: the log against the dumped registers
python3 -I "$here/tapcheck.py" "$desc" "$work/a/mame.dump" "$work/a/mame.taps" "sound regs" > "$work/tc.txt" &&
    grep -q "48 writes into sound regs (4 bytes of it), 11 frames checked, 0 came out wrong, 0 times went back" "$work/tc.txt" &&
    ok "tapcheck.py: the log gives the dumped registers" || { fail "tapcheck.py"; cat "$work/tc.txt"; }
rm -rf "$work/b"; mkdir "$work/b"
"$work/model" "$work/b" -script "$work/script.txt" -tapdata 7
set +e; python3 -I "$here/tapcheck.py" "$desc" "$work/a/mame.dump" "$work/b/model.taps" "sound regs" > "$work/tc.txt"; got=$?; set -e
[ $got = 1 ] && grep -q "first: frame 2 at 4002" "$work/tc.txt" && ok "tapcheck.py catches a wrong write (exit 1)" || { fail "tapcheck.py, a wrong write: exit $got"; cat "$work/tc.txt"; }

# ---- pix2png.py
python3 -I "$here/pix2png.py" "$work/a/mame.pix" "$work/png" --rot 90 --prefix m > /dev/null
n=$(ls "$work/png" | wc -l | tr -d ' ')
if [ "$n" = 3 ] && python3 -I -c "
import sys; sys.path.insert(0, '$kit/tools'); import png256
w, h, rows = png256.read('$work/png/m00004.png')
sys.exit(0 if (w, h) == (4, 6) and rows[5][3] == (9, 0, 4) else 1)   # (the raw 5,0 turned)"; then ok "pix2png.py: 3 pictures, turned to 4 by 6"; else fail "pix2png.py"; fi

# ---- png256.py on the .pix files: diff and zoom
rm -rf "$work/b"; mkdir "$work/b"
"$work/model" "$work/b" -script "$work/script.txt" -pixel 8
png() { python3 -I "$kit/tools/png256.py" "$@"; }
set +e; png diff "$work/a/mame.pix" "$work/b/model.pix" --out "$work/pd.png" > "$work/pd.txt"; got=$?; set -e
if [ $got = 1 ] && grep -q "^frame 8: 1 pixel differs, x 5-5, y 0-0" "$work/pd.txt" &&
   grep -q "^2 of 3 frames the same, the first difference at frame 8" "$work/pd.txt" && [ -s "$work/pd.png" ]; then
    ok "png256.py diff: frame 8's pixel at 5,0 (exit 1)"
else fail "png256.py diff of a wrong pixel: exit $got"; cat "$work/pd.txt"; fi
png diff "$work/a/mame.pix" "$work/a/model.pix" > /dev/null && ok "png256.py diff: the same pictures (exit 0)" || fail "png256.py diff of the same"
png diff "$work/a/mame.pix:4" "$work/png/m00004.png" > /dev/null && fail "png256.py diff: a turned picture taken as the same" || true
if png zoom "$work/a/mame.pix:4" "$work/z.png" 5 0 1 1 3 > /dev/null && python3 -I -c "
import sys; sys.path.insert(0, '$kit/tools'); import png256
w, h, rows = png256.read('$work/z.png')
sys.exit(0 if (w, h) == (3, 3) and {px for r in rows for px in r} == {(9, 0, 4)} else 1)"; then ok "png256.py zoom: frame 4's 5,0, 3 times the size"; else fail "png256.py zoom"; fi

# ---- mame-dump.sh with a stand-in mame
mkdir -p "$work/bin" "$work/w"
cat > "$work/bin/mame" <<'EOF'
#!/bin/sh
{ echo "SDL_VIDEODRIVER=$SDL_VIDEODRIVER"; for a in "$@"; do echo "$a"; done; } > "$MC_OUT/args.txt"
while [ $# -gt 0 ]; do [ "$1" = -rompath ] && ls "$2" > "$MC_OUT/rompath.txt"; shift; done
[ -n "$FAKE_MAME_FAIL" ] || echo "frames $MC_FRAMES" > "$MC_OUT/mame.done"
EOF
chmod +x "$work/bin/mame"
echo zip > "$work/w/some-set.zip"
echo zip > "$work/w/parent.zip"
PATH="$work/bin:$PATH" "$here/mame-dump.sh" "$desc" "$work/w/out" -roms "$work/w/some-set.zip" -roms "$work/w/parent.zip" \
    -script "$work/script.txt" > /dev/null || fail "mame-dump.sh with the stand-in"
args=$work/w/out/args.txt
missing=
for flag in SDL_VIDEODRIVER=dummy fakeboard -noreadconfig -video none -videodriver dummy -window -nomaximize -sound none \
    -nothrottle -skip_gameinfo -seconds_to_run -autoboot_script -cfg_directory -nvram_directory; do
    grep -qxF -- "$flag" "$args" || missing="$missing $flag"
done
[ -z "$missing" ] && ok "mame-dump.sh runs MAME headless with a time limit" || fail "mame-dump.sh misses:$missing"
grep -qx -- -fullscreen "$args" && fail "mame-dump.sh passed -fullscreen"
secs=$(sed -n '/^-seconds_to_run$/{n;p;}' "$args")
[ "$secs" = 31 ] && ok "-seconds_to_run 31 for 12 frames at 60 a second" || fail "-seconds_to_run $secs"
[ "$(tr '\n' ' ' < "$work/w/out/rompath.txt")" = "cfg fakeboard.zip nvram parent.zip snap " ] &&
    ok "the rompath has the set as fakeboard.zip and the parent under its name" || fail "rompath: $(cat "$work/w/out/rompath.txt")"
set +e
FAKE_MAME_FAIL=1 PATH="$work/bin:$PATH" "$here/mame-dump.sh" "$desc" "$work/w/out2" -roms "$work/w/some-set.zip" > /dev/null 2>&1
got=$?
set -e
[ $got = 1 ] && ok "mame-dump.sh fails when MAME stops early" || fail "mame-dump.sh exit $got when MAME stopped early"

if [ $fails -gt 0 ]; then
    echo "mame-compare self-test: $fails failed"
    exit 1
fi
echo "mame-compare self-test: all passed"

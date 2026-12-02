#!/bin/sh
# test/run.sh -- everything about the kit that a Mac can check.
#
#   test/run.sh [example ...]      default: the template's plugin and every example
#
# For each plugin:
#   1. its own main.c is built for the Mac and run against models of the
#      console, the card, the pads and the PSRAM (test/host/host.c), with a
#      script of inputs; what it showed, played, sent and wrote is checked
#   2. the lists it sent the console are played to the SDK's real Z80
#      kernel in headless MAME (tools/mame-replay.sh), and MAME's picture
#      must be the model's, pixel for pixel
# and for the card examples, on FAT16, FAT32 and exFAT images made by
# tools/mkcard.sh (hdiutil on a Mac), macOS's own fsck and a mount afterwards.
# On Linux, with dosfstools and mtools, the FAT16 and FAT32 cards in an MBR
# (the ones tools/new-plugin.py's tests make) work too: fsck.fat checks
# them and mtools reads the save. exFAT and GPT images need a Mac, and are
# skipped elsewhere. NO_HDIUTIL=1 takes the Linux way on a Mac.
#
# Output in $TMPDIR/parrotcart-test (pictures: */screen.png).
# NO_MAME=1 skips step 2. Step 2 needs mame, sjasmplus and the ColecoVision
# BIOS, coleco.zip (MAME's name for it), which the kit doesn't have. Put
# coleco.zip in a folder of your own and name that folder in MAME_ROMPATH:
#   MAME_ROMPATH=$HOME/mame/roms test/run.sh
# or put it where MAME already looks: the rompath in its mame.ini, or with
# no mame.ini, a roms folder in the folder you run this from. Without it,
# step 2 is skipped and the script says why.
# What this can't check is the cart itself: USB, the real card, the PSRAM
# chip, timing on the bus. docs/testing.md has the console test plan.
set -e
kit=$(cd "$(dirname "$0")/.." && pwd)
out=${TMPDIR:-/tmp}/parrotcart-test
mkdir -p "$out"
# a name that isn't a test here would run nothing and pass: say so instead
names=$(sed -n 's/^if wanted \([A-Za-z0-9_-]*\);.*/\1/p' "$0" | sort -u)
for want in "$@"; do
    printf '%s\n' "$names" | grep -qx -- "$want" || {
        echo "test/run.sh: no test called \"$want\". The tests:" $names >&2
        exit 2
    }
done
nl='
'
status=0
have_mame=1
[ -n "$NO_MAME" ] && have_mame=0
command -v mame >/dev/null 2>&1 && command -v sjasmplus >/dev/null 2>&1 || have_mame=0
[ $have_mame = 1 ] || echo "(no MAME step: NO_MAME is set, or mame or sjasmplus isn't installed)"
# is the BIOS where MAME looks? (asked headless, as tools/mame-replay.sh runs MAME)
. "$kit/tools/mame/bios.sh"
if [ $have_mame = 1 ] && ! bios_check; then
    have_mame=0
    echo "(no MAME step, so the lists aren't played to the real kernel:"
    printf '%s\n' "$bios_why" | sed 's/^/  /'
    echo "  docs/testing.md has more.)"
fi

# run NAME DIR [build options] [patterns] -- with PC_* in the environment;
# then the log must match each pattern (grep -E). The build options come
# first, as test/host/build.sh and sim/run.sh take them, for a plugin with
# sources outside DIR: --src PATTERN, --vendor PATTERN (someone else's
# code: no UBSan, no warnings), --include DIR, --define NAME[=V]. (sh keeps
# a function's PC_*=... after it returns: they are cleared, so one run's
# script isn't the next's.)
# A frame plugin whose lists run back to back says so in its CMakeLists.txt
# (parrotcart_frames(TARGET BACK_TO_BACK)), or PC_BACK_TO_BACK=1 here: the
# model and the MAME step then check that the console goes straight from
# one list into the next, instead of failing lists longer than a frame.
run() {
    run_one "$@"
    unset PC_SCRIPT PC_END PC_CARD PC_OPEN PC_ID PC_NO_PSRAM PC_NO_LAUNCH PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3
}
run_one() {
    name=$1; dir=$2; shift 2
    o=$out/$name
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$name"
    # the build's options, a line each (so a value keeps its spaces), and no globbing until build.sh
    bopts=
    while [ $# -gt 1 ]; do
        case "$1" in --src|--vendor|--include|--define) bopts="$bopts$1$nl$2$nl"; shift 2 ;; *) break ;; esac
    done
    [ -d "$dir" ] || { echo "  (not here: $dir)"; return 0; }
    set -f; IFS=$nl
    # shellcheck disable=SC2086
    if ! "$kit/test/host/build.sh" "$dir" "$o/run" $bopts 2>"$o/build.log"; then built=0; else built=1; fi
    set +f; IFS=' 	'"$nl"
    if [ $built = 0 ]; then
        echo "  the Mac build FAILED:"; sed 's/^/    /' "$o/build.log" | head -20; status=1
        unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3; return 0
    fi
    if grep -v '^ld: warning' "$o/build.log" | grep -q 'warning:'; then echo "  FAIL: warnings:"; grep 'warning:' "$o/build.log" | sed 's/^/    /' | head; status=1; fi
    PC_OUT=$o "$o/run" || status=1
    # (sh keeps a function's VAR=value prefixes set after it: not into the next run)
    unset PC_SCRIPT PC_OPEN PC_CARD PC_NO_PSRAM PC_END PC_BACK_TO_BACK PC_B2B_T PC_B2B_PSG PC_NEED0 PC_NEED1 PC_NEED2 PC_NEED3
    for want in "$@"; do
        grep -Eq -- "$want" "$o/log.txt" || { echo "  FAIL: nothing in $o/log.txt matches: $want"; status=1; }
    done
    python3 -I "$kit/tools/png256.py" check "$o/screen.png" >/dev/null || { echo "  FAIL: screen.png isn't a 256x192 screenshot"; status=1; }
    if [ $have_mame = 1 ]; then
        if "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 120 >"$o/mame.log" 2>&1 &&
           python3 -I "$kit/tools/png256.py" same "$o/screen.png" "$o/mame-256x192.png" >>"$o/mame.log" 2>&1; then
            echo "  MAME: the real kernel shows the same picture ($(grep -o '[0-9]* of [0-9]* lists run' "$o/mame.log"))"
            if grep -q 'longer than their TV frame' "$o/mame.log" && ! grep -q 'replay: 0 lists took longer' "$o/mame.log"; then
                echo "  FAIL in MAME: $(grep 'longer than' "$o/mame.log")"; status=1
            fi
            if grep -q 'lists back to back' "$o/mame.log"; then
                if grep -q ' 0 of them followed by a wait' "$o/mame.log"; then
                    echo "  MAME: $(grep -o '[0-9]* lists back to back' "$o/mame.log"), none followed by a wait"
                else echo "  FAIL in MAME: $(grep 'back to back' "$o/mame.log" | sed 's/^replay: //')"; status=1; fi
            fi
        else
            echo "  FAIL in MAME:"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1
        fi
    fi
}

wanted() { [ -z "$ONLY" ] && return 0; case " $ONLY " in *" $1 "*) return 0 ;; esac; return 1; }
ONLY="$*"

# The card helpers leave the caller's variables alone: each runs in a
# subshell, ( ... ), so the names it uses are its own, and a check that
# fails sets status=1 through its exit code.

# a card image: FILESYSTEM:LAYOUT:NAME -> $out/card-NAME.cdr, from a small
# tree, with more folders if asked (card SPEC /FOLDER ...). FILESYSTEM and
# LAYOUT are hdiutil's names; tools/mkcard.sh makes it (a plugin's own
# cards too: it gives the volume a name, which hdiutil needs when the
# folder's name is longer than 11 characters)
card() (
    fsname=${1%%:*}; rest=${1#*:}; layout=${rest%%:*}; cname=${rest#*:}
    shift
    tree=$out/tree
    rm -rf "$tree" "$out/card-$cname.cdr"
    mkdir -p "$tree/NOTES" "$tree/PLUGINS"
    for d in "$@"; do mkdir -p "$tree$d"; done
    printf 'Hello from the card.\nThis is the first file.\n' > "$tree/A first file.txt"
    i=1; : > "$tree/NOTES/Long story.txt"
    while [ $i -le 60 ]; do echo "Line $i of a story long enough to scroll, and to wrap around the screen's 30 columns." >> "$tree/NOTES/Long story.txt"; i=$((i + 1)); done
    case $fsname in "MS-DOS FAT16") fs=fat16 ;; "MS-DOS FAT32") fs=fat32 ;; *) fs=exfat ;; esac
    case $layout in GPT*) lay=gpt ;; *) lay=mbr ;; esac
    "$kit/tools/mkcard.sh" "$tree" "$out/card-$cname.cdr" $fs $lay
)

# hdiutil detach, again with -force if the disk is busy (Spotlight, or
# another test's attach at the same moment)
detach() { hdiutil detach -quiet "$1" 2>/dev/null || { sleep 1; hdiutil detach -quiet -force "$1"; }; }

# without hdiutil (Linux): the first partition's byte offset in an MBR image
part_offset() { python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(512); print(struct.unpack_from("<I", d, 454)[0] * 512 if d[510:512] == b"\x55\xaa" else 0)' "$1"; }
# (NO_HDIUTIL=1: the Linux way on a Mac too, with Homebrew's dosfstools
# and mtools)
have_hdiutil=0
[ -n "${NO_HDIUTIL:-}" ] || ! command -v hdiutil >/dev/null 2>&1 || have_hdiutil=1
# a card spec only a Mac can make (exFAT, or GPT): say so, and skip it
mac_only() {
    [ $have_hdiutil = 0 ] || return 1
    case $1 in ExFAT:*|*:GPT*) echo "  (skipped on this computer: $1 needs a Mac's hdiutil)"; return 0 ;; esac
    return 1
}

# macOS's opinion of an image the plugin wrote to: fsck (card_fsck NAME FS,
# FS as hdiutil names it: "MS-DOS FAT32", ExFAT)
card_fsck() { fsck_card "$@" || status=1; }
fsck_card() (
    cname=$1; fs=$2
    img=$out/card-$cname.cdr
    if [ $have_hdiutil = 0 ]; then
        # (Linux: fsck.fat on a copy of the partition, as it takes no offset)
        case $fs in ExFAT) echo "  FAIL: an exFAT card needs a Mac's hdiutil"; exit 1 ;; esac
        command -v fsck.fat >/dev/null 2>&1 || { echo "  FAIL: no fsck.fat: install dosfstools (and mtools)"; exit 1; }
        off=$(part_offset "$img")
        dd if="$img" of="$out/fsck-$cname.part" bs=512 skip=$((off / 512)) 2>/dev/null
        fsck_ok=1
        fsck.fat -n "$out/fsck-$cname.part" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck.fat"; fsck_ok=0; }
        rm -f "$out/fsck-$cname.part"
        [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  fsck.fat: clean"
        [ $fsck_ok = 1 ]
        exit
    fi
    dev=$(hdiutil attach -nomount -readonly "$img" | awk '$1 ~ /s[0-9]+$/ {d = $1} END {print d}')
    whole=${dev%s*}
    fsck_ok=1
    case $fs in ExFAT) fsck_exfat -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_exfat"; fsck_ok=0; } ;;
                *) fsck_msdos -n "$dev" >"$out/fsck-$cname.log" 2>&1 || { echo "  FAIL: fsck_msdos"; fsck_ok=0; } ;; esac
    detach "$whole"
    [ $fsck_ok = 1 ] && [ $# = 2 ] && echo "  macOS: fsck clean"
    [ $fsck_ok = 1 ]
)

# card_fsck, then the save file's bytes: 512 of them, starting with MAGIC,
# a run count at byte 8 (card_check NAME FS RUNS [/PATH/OF.SAV MAGIC]:
# /SDCARD.SAV and PCSAVE1)
card_check() { check_card "$@" || status=1; }
check_card() (
    cname=$1; fs=$2; runs=$3; save=${4:-/SDCARD.SAV}; magic=${5:-PCSAVE1}
    ok=1
    fsck_card "$cname" "$fs" quiet || ok=0
    img=$out/card-$cname.cdr
    mnt=$out/mnt-$cname
    mkdir -p "$mnt"
    if [ $have_hdiutil = 1 ]; then
        hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$img"
        file=$mnt$save
    else
        # (Linux: mtools copies the save out, the partition at its byte offset)
        file=$out/save-$cname.bin
        rm -f "$file"
        MTOOLS_SKIP_CHECK=1 mcopy -n -i "$img@@$(part_offset "$img")" "::$save" "$file" 2>/dev/null || true
    fi
    got=$(python3 -I -c 'import struct,sys; d=open(sys.argv[1],"rb").read(); print(len(d), d[:len(sys.argv[2])].decode(), struct.unpack_from("<I", d, 8)[0])' "$file" "$magic" 2>&1) || true
    [ $have_hdiutil = 0 ] || detach "$mnt"
    if [ "$got" = "512 $magic $runs" ]; then echo "  $([ $have_hdiutil = 1 ] && echo macOS || echo fsck.fat): fsck clean, $save is 512 bytes, run $runs"
    else echo "  FAIL: $save on the card: $got (wanted run $runs)"; ok=0; fi
    [ $ok = 1 ]
)

# test/b2b, made wrong on purpose: the model must fail it with PATTERN
# (b2b_fails NAME LIST_T BLANK_WRITES PATTERN [K]: K, its sound as 100
# writes of K bytes), and MAME see the gaps
b2b_fails() {
    o=$out/$1
    rm -rf "$o"; mkdir -p "$o"
    printf '%s\n' "$1"
    "$kit/test/host/build.sh" "$kit/test/b2b" "$o/run" 2>"$o/build.log" || { echo "  the Mac build FAILED"; status=1; return 0; }
    if PC_OUT=$o PC_END=500 PC_BACK_TO_BACK=1 PC_B2B_T=$2 PC_B2B_VB=$3 PC_B2B_PSG=${5:-0} "$o/run" >"$o/out.txt"; then
        echo "  FAIL: the model passed it"; status=1
    elif grep -q "$4" "$o/out.txt"; then
        echo "  the model fails it, as it should: $(grep -o "$4" "$o/out.txt" | head -1)"
    else
        echo "  FAIL: the model failed it for something else:"; head -3 "$o/out.txt" | sed 's/^/    /'; status=1
    fi
    if [ $have_mame = 1 ] && [ "$3" = 0 ]; then
        "$kit/tools/mame-replay.sh" "$o/lists.bin" "$o" 60 >"$o/mame.log" 2>&1 || true
        if grep -q ' [1-9][0-9]* of them followed by a wait' "$o/mame.log"; then
            echo "  MAME: $(grep -o '[0-9]* of them followed by a wait' "$o/mame.log")"
        else echo "  FAIL in MAME: no wait seen"; tail -3 "$o/mame.log" | sed 's/^/    /'; status=1; fi
    fi
}

# ---- the plugin in src/ (tools/new-plugin.py rewrites this part) ----
# Each run fails on any rule the models see (test/host/host.c). After a
# run's folder, add what your plugin's log must show, as grep -E patterns:
# its note ('note "Saved"'), PSG bytes ('psg 9F'), MIDI ('midi 90 3C').
#
# Jungle King: built with the kit's libraries it uses (as CMakeLists.txt
# has them), from a card image tools/mkcard.sh makes. The ROMs are yours:
# JK_ROMS=<your MAME junglek.zip> plays the game (the zip goes only onto
# the card image, in $out); without it, only the card without them runs.
# (The board against MAME, frame by frame: test/jk/compare.sh. The cart's
# time for each list: test/bench.c on tools/armcount.)
jk() {
    jkname=$1; shift
    run "$jkname" "$kit/src" --src '../lib/ay8910/ay8910.c' --src '../lib/arcade/arclist.c' \
        --src '../lib/arcade/arcdac.c' --src '../lib/arcade/arcscreen.c' --src '../lib/arcade/arcroms.c' \
        --src '../lib/scalen/scalen.c' --src '../lib/scalen/scfit.c' \
        --define Z80_NO_TRACE --define Z80_COMPACT=1 "$@"
}
# jkcard NAME [ZIP]: $out/jk-NAME.cdr, the card's folders (and the zip in /JUNGLEK)
jkcard() (
    t=$out/jk-tree-$1
    rm -rf "$t" "$out/jk-$1.cdr"
    mkdir -p "$t/JUNGLEK" "$t/PLUGINS/ARCADE"
    [ -z "${2:-}" ] || cp "$2" "$t/JUNGLEK/junglek.zip"
    "$kit/tools/mkcard.sh" "$t" "$out/jk-$1.cdr" fat32 >"$out/jk-$1.log" 2>&1 ||
        { echo "jkcard: tools/mkcard.sh failed ($out/jk-$1.log)"; exit 1; }
)
if wanted junglek-noroms; then
    jkcard empty || status=1
    PC_CARD=$out/jk-empty.cdr PC_END=3000 \
        jk junglek-noroms 'note "JK: 21 ROMs missing: kn21-1.bin' 'back to the menu'
fi
if wanted junglek; then
    # a coin, 1 player, then right and a jump
    if [ -z "${JK_ROMS:-}" ]; then echo "junglek: not run (JK_ROMS isn't set: your MAME junglek.zip)"
    else
        jkcard roms "$JK_ROMS" || status=1
        PC_CARD=$out/jk-roms.cdr PC_END=16000 \
            PC_SCRIPT="6000:key=* 6150:key= 7000:key=1 7150:key= 10000:joy=right 10600:joy=right+fire 10800:joy= 15800:snap=play" \
            jk junglek 'note "JK [0-9]+/s 0 late' 'back to the menu'
    fi
fi
if wanted junglek-usb; then
    # the same from a USB pad: - for the coin, + to start, the d-pad and a face button
    if [ -z "${JK_ROMS:-}" ]; then echo "junglek-usb: not run (JK_ROMS isn't set: your MAME junglek.zip)"
    else
        jkcard roms "$JK_ROMS" || status=1
        PC_CARD=$out/jk-roms.cdr PC_END=16000 \
            PC_SCRIPT="2000:pad= 6000:pad=minus 6150:pad= 7000:pad=plus 7150:pad= 10000:pad=right 10600:pad=right+south 10800:pad= 15800:snap=usb" \
            jk junglek-usb 'usb: the port is a host' 'note "JK [0-9]+/s 0 late' 'back to the menu'
    fi
fi
# The set the menu found (firmware 1.11, PC_NEED0) when it isn't Jungle
# King's: the screen says which files are missing, and the menu is told it
# was the wrong one (cvsd_need_bad), so it asks for another next time
if wanted junglek-wrong; then
    t=$out/jk-tree-wrong
    rm -rf "$t"; mkdir -p "$t/MAME"
    python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1], "w").writestr("readme.txt", "not a ROM")' "$t/MAME/junglek.zip"
    "$kit/tools/mkcard.sh" "$t" "$out/jk-wrong.cdr" fat32 >/dev/null
    PC_CARD=$out/jk-wrong.cdr PC_NEED0=/MAME/junglek.zip PC_END=3000 \
        jk junglek-wrong 'note "JK: 21 ROMs missing: kn21-1.bin' 'cvsd_need_bad\(0\): /MAME/junglek.zip'
fi
# With JUNGLEK_ZIP=junglek.zip (the user's own set; JK_ROMS does too): the
# set where the menu found it, in a folder of the user's own
if wanted junglek-need; then
    need_zip=${JUNGLEK_ZIP:-${JK_ROMS:-}}
    if [ -z "$need_zip" ]; then echo "junglek-need: not run (JUNGLEK_ZIP isn't set: your MAME junglek.zip)"
    else
        t=$out/jk-tree-need
        rm -rf "$t"; mkdir -p "$t/MAME/roms"
        cp "$need_zip" "$t/MAME/roms/junglek.zip"
        "$kit/tools/mkcard.sh" "$t" "$out/jk-need.cdr" fat32 >/dev/null
        PC_CARD=$out/jk-need.cdr PC_NEED0=/MAME/roms/junglek.zip PC_END=4000 \
            jk junglek-need 'note "JK [0-9]+/s'
    fi
fi
# With JUNGLEK_ZIP (or JK_ROMS): the settings page (keypad 3, lib/dips).
# The plugin is built with DIPS_NO_CREATE (CMakeLists.txt): it writes only
# into a junglek.dip that's there, as firmware 1.14's menu makes it, 16
# zero bytes. (a) That file, read as MAME's defaults: lives set from 3 to 5
# on the page, closed with 3; the file has them, fsck is clean, the board
# started again (the card mounted again for the save, its file system
# being in the picture's buffers), and a game shows them. (b) The same card
# again with the page left shut: 5 lives from the start. (c) A card with no
# file, the page never opened: none made, and 3 lives. (e) A card with no
# file, lives set to 5: the page says the change isn't saved, the game
# starts again with them, and no file is made. (f) In a game, the page
# opened and closed with nothing changed, once with 3 and once with fire
# (a jump): the page stays up while fire is held and closes when it's let
# go, so the game never sees it, and the two runs' lists are the same
# bytes. A third run presses fire just after the page has closed: the
# player jumps for the vine, so a jump would show.
jk_dips() {     # NAME CARD END SCRIPT, then the log's patterns
    jdname=$1; jdcard=$2; jdend=$3; jdscript=$4; shift 4
    PC_CARD=$jdcard PC_NEED0=/ARCADE/junglek.zip PC_END=$jdend PC_SCRIPT=$jdscript \
        jk "$jdname" --src '../lib/dips/dips.c' --src '../lib/dips/dipscard.c' --define DIPS_NO_CREATE "$@"
}
jk_dip_bytes() {   # IMAGE: junglek.dip's bytes, or "none"
    mnt=$out/mnt-junglek; mkdir -p "$mnt"
    hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mnt" "$1"
    if [ -e "$mnt/ARCADE/junglek.dip" ]; then od -An -tx1 "$mnt/ARCADE/junglek.dip" | tr -d ' \n'; else echo none; fi
    detach "$mnt"
}
# the lives waiting in a screenshot: the white figures at the bottom left
# (from line 184, x 0-95), side by side with no gap, so counted by their
# heads, the runs of white on line 184
jk_lives() {    # NAME WANT
    n=$(python3 -I -c 'import struct, sys, zlib
d = open(sys.argv[1], "rb").read()
pos, idat = 8, b""
while pos < len(d):
    n, t = struct.unpack(">I4s", d[pos:pos + 8])
    if t == b"IHDR": w = struct.unpack(">I", d[pos + 8:pos + 12])[0]
    if t == b"IDAT": idat += d[pos + 8:pos + 8 + n]
    pos += 12 + n
raw = zlib.decompress(idat)                 # (host.c writes every line unfiltered, a colour a byte)
head = [raw[184 * (w + 1) + 1 + x] == 15 for x in range(96)]
print(sum(1 for x in range(96) if head[x] and (x == 0 or not head[x - 1])))' "$out/$1/lives.png") || n="?"
    if [ "$n" = "$2" ]; then echo "  $1: a game shows $n lives waiting"; else echo "  FAIL: $1: $n lives waiting, not $2"; status=1; fi
}
# the page's line 19 lit or not (NOT SAVED: GET FIRMWARE 1.14): any pixel not black
jk_row19() {    # PNG
    python3 -I -c 'import struct, sys, zlib
d = open(sys.argv[1], "rb").read()
pos, idat = 8, b""
while pos < len(d):
    n, t = struct.unpack(">I4s", d[pos:pos + 8])
    if t == b"IHDR": w = struct.unpack(">I", d[pos + 8:pos + 12])[0]
    if t == b"IDAT": idat += d[pos + 8:pos + 8 + n]
    pos += 12 + n
raw = zlib.decompress(idat)
print(sum(1 for y in range(152, 160) for x in range(w) if raw[y * (w + 1) + 1 + x] > 1))' "$1"
}
jk_fsck() {     # IMAGE
    dev=$(hdiutil attach -nomount -readonly "$1" | awk '$1 ~ /s[0-9]+$/ {d = $1} END {print d}')
    if fsck_msdos -n "$dev" >"$1.fsck.log" 2>&1; then echo "  macOS: fsck clean"; else echo "  FAIL: fsck_msdos ($1.fsck.log)"; status=1; fi
    detach "${dev%s*}"
}
if wanted junglek-dips; then
    dips_zip=${JUNGLEK_ZIP:-${JK_ROMS:-}}
    if [ -z "$dips_zip" ]; then echo "junglek-dips: not run (JUNGLEK_ZIP isn't set: your MAME junglek.zip)"
    elif [ $have_hdiutil = 0 ]; then echo "junglek-dips: not run (it needs a Mac's hdiutil)"
    else
        t=$out/jk-tree-dips
        rm -rf "$t"; mkdir -p "$t/ARCADE" "$t/PLUGINS/ARCADE"
        cp "$dips_zip" "$t/ARCADE/junglek.zip"
        "$kit/tools/mkcard.sh" "$t" "$out/jk-nodips.cdr" fat32 >/dev/null
        cp "$out/jk-nodips.cdr" "$out/jk-notsaved.cdr"
        head -c 16 /dev/zero > "$t/ARCADE/junglek.dip"
        "$kit/tools/mkcard.sh" "$t" "$out/jk-dips.cdr" fat32 >/dev/null
        # the page opened as the game runs its attract mode: down to LIVES,
        # right twice (3 to 5), closed with 3; then a coin and a game
        open_page="5000:key=3 5100:key= 5500:snap=page 5600:joy=down 5700:joy= 5800:joy=right 5900:joy=
            6000:joy=right 6100:joy= 6500:snap=changed 6600:key=3 6700:key= 12000:key=* 12150:key=
            13000:key=1 13150:key= 20000:snap=lives"
        no_page="6000:key=* 6150:key= 7000:key=1 7150:key= 14000:snap=lives"
        # (a)
        jk_dips junglek-dips "$out/jk-dips.cdr" 21000 "$open_page" 'note "JK [0-9]+/s 0 late'
        o=$out/junglek-dips
        if grep -q 'settings not saved' "$o/log.txt"; then echo "  FAIL: the page's change wasn't saved"; status=1; fi
        dip=$(jk_dip_bytes "$out/jk-dips.cdr")
        case $dip in 4449505301032fff00000000000000*) echo "  macOS: /ARCADE/junglek.dip, the menu's, now has lives 5: $dip" ;;
        *) echo "  FAIL: /ARCADE/junglek.dip is $dip"; status=1 ;; esac
        jk_fsck "$out/jk-dips.cdr"
        if [ "$(jk_row19 "$o/changed.png")" != 0 ]; then echo "  FAIL: the page says the change isn't saved"; status=1; fi
        jk_lives junglek-dips 4
        # (b)
        jk_dips junglek-dips-kept "$out/jk-dips.cdr" 15000 "$no_page" 'note "JK [0-9]+/s 0 late'
        jk_lives junglek-dips-kept 4
        # (c)
        jk_dips junglek-dips-none "$out/jk-nodips.cdr" 15000 "$no_page" 'note "JK [0-9]+/s 0 late'
        jk_lives junglek-dips-none 2
        dip=$(jk_dip_bytes "$out/jk-nodips.cdr")
        if [ "$dip" = none ]; then echo "  macOS: no junglek.dip where the page was never opened"
        else echo "  FAIL: a card whose page was never opened has junglek.dip: $dip"; status=1; fi
        # (e)
        jk_dips junglek-dips-notsaved "$out/jk-notsaved.cdr" 21000 "$open_page" 'note "JK: settings not saved"'
        o=$out/junglek-dips-notsaved
        if [ "$(jk_row19 "$o/changed.png")" -gt 0 ]; then echo "  the page: NOT SAVED: GET FIRMWARE 1.14 (line 19 lit)"
        else echo "  FAIL: the page doesn't say the change isn't saved"; status=1; fi
        jk_lives junglek-dips-notsaved 4
        dip=$(jk_dip_bytes "$out/jk-notsaved.cdr")
        if [ "$dip" = none ]; then echo "  macOS: no junglek.dip made (DIPS_NO_CREATE)"
        else echo "  FAIL: junglek.dip was made: $dip"; status=1; fi
        jk_fsck "$out/jk-notsaved.cdr"
        # (f) the page opened at 11000 in a game, closed with 3 or with fire
        # (pressed at 11300, let go at 11600)
        in_game="6000:key=* 6150:key= 7000:key=1 7150:key= 11000:key=3 11100:key= 11200:snap=page"
        after="12000:snap=after 12600:snap=later"
        jk_dips junglek-dips-close3 "$out/jk-nodips.cdr" 13000 "$in_game 11300:key=3 11500:snap=closing 11600:key= $after" \
            'note "JK [0-9]+/s 0 late'
        jk_dips junglek-dips-closefire "$out/jk-nodips.cdr" 13000 "$in_game 11300:joy=fire 11500:snap=closing 11600:joy= $after" \
            'note "JK [0-9]+/s 0 late'
        jk_dips junglek-dips-firejump "$out/jk-nodips.cdr" 13000 "$in_game 11300:key=3 11600:key= 11650:joy=fire 11950:joy= $after" \
            'note "JK [0-9]+/s 0 late'
        c3=$out/junglek-dips-close3 cf=$out/junglek-dips-closefire
        if cmp -s "$cf/page.png" "$cf/closing.png"; then echo "  the page stays up while fire is held"
        else echo "  FAIL: the page didn't stay up while fire was held"; status=1; fi
        if cmp -s "$c3/lists.bin" "$cf/lists.bin"; then echo "  closed with fire: the same lists as closed with 3 (no jump)"
        else echo "  FAIL: closing with fire gave other lists than closing with 3"; status=1; fi
        if cmp -s "$c3/later.png" "$out/junglek-dips-firejump/later.png"; then echo "  FAIL: fire just after the page closed made no jump"; status=1
        else echo "  fire just after the page closed: a jump (the picture differs)"; fi
        dip=$(jk_dip_bytes "$out/jk-nodips.cdr")
        if [ "$dip" = none ]; then echo "  macOS: still no junglek.dip (nothing changed)"
        else echo "  FAIL: junglek.dip was made: $dip"; status=1; fi
    fi
fi
# ---- the examples ----
# (left out with examples/: tools/new-plugin.py --examples keeps them)

[ $status = 0 ] && if [ $have_mame = 1 ]; then echo "all checks passed (pictures: $out/*/screen.png)"
else echo "all checks passed on the models, with no MAME step (above: why) (pictures: $out/*/screen.png)"; fi
exit $status

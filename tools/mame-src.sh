#!/bin/sh
# tools/mame-src.sh -- MAME's source, at the version of the MAME here, for
# porting a driver (references/porting.md, "MAME's source").
#
#   tools/mame-src.sh get PATTERN...   add these paths to the copy at
#                                      $MAME_SRC (made the first time)
#   tools/mame-src.sh find WORD        the paths in MAME's tree with WORD in
#                                      them (which folder a driver is in)
#   tools/mame-src.sh check            where the copy is, its version, and
#                                      whether it is the MAME here's
#
# The copy is a sparse checkout of github.com/mamedev/mame at the tag of
# the MAME here (`mame -version` 0.288 is the tag mame0288; MAME_TAG=
# names another): only the paths asked for are on disk, as MAME's own
# files. A pattern is git's: a file, a folder (ending in /), or a name
# with *. For a driver, take its files and the devices it uses:
#
#   MAME_SRC=$HOME/mame-src tools/mame-src.sh get \
#       'src/mame/nintendo/popeye*' 'src/mame/nintendo/nl_popeye*' \
#       src/devices/cpu/z80/ 'src/devices/sound/ay8910*'
#
# Source only: MAME's repository has no ROMs. Nothing here needs a
# GitHub account. The copy is read, never built.
set -e
[ -n "$MAME_SRC" ] || { echo "mame-src.sh: MAME_SRC is the folder for MAME source (references/porting.md)" >&2; exit 2; }
case $MAME_SRC in /*) src=$MAME_SRC ;; *) src=$(pwd)/$MAME_SRC ;; esac
url=${MAME_GIT:-https://github.com/mamedev/mame.git}

# a copy of ours: its own repository (never one it sits inside), of MAME
ours() {
    [ -d "$src/.git" ] || return 1
    top=$(git -C "$src" rev-parse --show-toplevel 2>/dev/null) || return 1
    [ "$top" = "$(cd "$src" && pwd -P)" ] || return 1
    case $(git -C "$src" config --get remote.origin.url) in *mame*) return 0 ;; esac
    return 1
}

# the tag of the MAME here: mame0288 for 0.288
mame_tag() {
    if [ -n "$MAME_TAG" ]; then echo "$MAME_TAG"; return; fi
    command -v mame >/dev/null 2>&1 || { echo "mame-src.sh: no mame here: name the version with MAME_TAG=mame0288" >&2; exit 2; }
    v=$(SDL_VIDEODRIVER=dummy mame -version 2>/dev/null | awk 'NR == 1 {print $1}')
    case $v in
        [0-9].[0-9]*) echo "mame$(echo "$v" | tr -d .)" ;;
        *) echo "mame-src.sh: mame -version said \"$v\": name the version with MAME_TAG=mame0288" >&2; exit 2 ;;
    esac
}

# what the copy has on disk
on_disk() {
    n=$(find "$src" -type f -not -path "$src/.git/*" | wc -l | tr -d ' ')
    echo "$n files, $(du -sk "$src" | awk '{printf "%d MB", $1 / 1024}') with git's own"
}

# the copy's tag
copy_tag() {
    git -C "$src" describe --tags --exact-match HEAD 2>/dev/null || git -C "$src" rev-parse --short HEAD
}

cmd=${1:-check}
[ $# -gt 0 ] && shift
case $cmd in
get)
    [ $# -gt 0 ] || { echo "usage: tools/mame-src.sh get PATTERN..." >&2; exit 2; }
    tag=$(mame_tag)
    if [ ! -d "$src/.git" ]; then
        [ ! -e "$src" ] || [ -z "$(ls -A "$src" 2>/dev/null)" ] || { echo "mame-src.sh: $src has other files in it" >&2; exit 2; }
        echo "mame-src.sh: MAME's tree at $tag into $src (no files yet)"
        # (a tag: git says it "is not a commit", which is only its note)
        git clone --quiet --filter=blob:none --no-checkout --depth 1 --branch "$tag" "$url" "$src" 2>&1 |
            grep -v 'is not a commit' >&2 || true
        [ -d "$src/.git" ] || { echo "mame-src.sh: no $tag at $url" >&2; exit 2; }
        git -C "$src" sparse-checkout init --no-cone
        : > "$src/.git/info/sparse-checkout"
    fi
    ours || { echo "mame-src.sh: $src isn't a copy of MAME's source made by this tool" >&2; exit 2; }
    have=$(copy_tag)
    [ "$have" = "$tag" ] || echo "mame-src.sh: the copy is $have, the MAME here $tag (MAME_TAG= to say which)" >&2
    # the patterns so far and the new ones, each once (README.md and
    # COPYING always: MAME's license is in them)
    list=$src/.git/info/sparse-checkout
    { cat "$list"; echo /README.md; echo /COPYING; for p in "$@"; do case $p in /*) echo "$p" ;; *) echo "/$p" ;; esac; done; } |
        awk 'NF && !seen[$0]++' > "$list.new"
    git -C "$src" sparse-checkout set --no-cone --stdin < "$list.new"
    rm -f "$list.new"
    git -C "$src" checkout --quiet --detach HEAD
    echo "mame-src.sh: $src: $have, $(on_disk)"
    ;;
find)
    ours || { echo "mame-src.sh: no copy at $src yet: tools/mame-src.sh get with a first path" >&2; exit 2; }
    # (the tree is there without the files: nothing is fetched)
    git -C "$src" ls-tree -r --name-only HEAD | grep -i -- "${1:?usage: tools/mame-src.sh find WORD}"
    ;;
check)
    ours || { echo "MAME_SRC=$src: no copy yet (tools/mame-src.sh get PATTERN...)"; exit 1; }
    have=$(copy_tag)
    tag=$(MAME_TAG=${MAME_TAG:-} mame_tag 2>/dev/null || echo "?")
    echo "MAME_SRC=$src: $have, $(on_disk); the MAME here: $tag"
    [ "$have" = "$tag" ] || { echo "  not the same version: read the driver at the MAME you run (MAME_TAG=$have to say so)"; exit 1; }
    ;;
*)
    echo "usage: tools/mame-src.sh get PATTERN... | find WORD | check" >&2; exit 2 ;;
esac

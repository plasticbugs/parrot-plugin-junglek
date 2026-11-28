#!/usr/bin/env python3
"""pix2png.py FILE.pix OUTDIR [--rot 0|90|180|270] [--prefix P] -- each picture in a
.pix file (a u32 frame, u16 width and height, then B G R A a pixel, as
dump.lua and mame_compare.h write them) as OUTDIR/Pnnnnn.png.

--rot turns it as MAME shows the game: 90 for a ROT90 driver (clockwise),
270 for ROT270. screen:pixels() is the screen's own bitmap, before MAME turns
it. tools/png256.py side puts two of them side by side with their
differences marked."""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import png256  # noqa: E402  (tools/png256.py)


def turn(px, w, h, rot):
    def at(x, y):
        k = (y * w + x) * 4
        return (px[k + 2], px[k + 1], px[k])
    if rot == 0:
        return [[at(x, y) for x in range(w)] for y in range(h)]
    if rot == 90:       # clockwise: the turned (x, y) is the raw (y, h - 1 - x)
        return [[at(y, h - 1 - x) for x in range(h)] for y in range(w)]
    if rot == 180:
        return [[at(w - 1 - x, h - 1 - y) for x in range(w)] for y in range(h)]
    return [[at(w - 1 - y, x) for x in range(h)] for y in range(w)]     # 270


def main():
    args = sys.argv[1:]
    rot, prefix, pos = 0, '', []
    i = 0
    while i < len(args):
        if args[i] == '--rot':
            rot = int(args[i + 1])
            i += 2
        elif args[i] == '--prefix':
            prefix = args[i + 1]
            i += 2
        else:
            pos.append(args[i])
            i += 1
    if len(pos) != 2 or rot not in (0, 90, 180, 270):
        print(__doc__.strip().split('\n')[0], file=sys.stderr)
        sys.exit(2)
    d = open(pos[0], 'rb').read()
    os.makedirs(pos[1], exist_ok=True)
    i, count = 0, 0
    while i + 8 <= len(d):
        n, w, h = struct.unpack_from('<IHH', d, i)
        px = d[i + 8:i + 8 + w * h * 4]
        i += 8 + w * h * 4
        png256.write(os.path.join(pos[1], '%s%05d.png' % (prefix, n)), turn(px, w, h, rot))
        count += 1
    print('pix2png.py: %d pictures in %s' % (count, pos[1]))


if __name__ == '__main__':
    main()

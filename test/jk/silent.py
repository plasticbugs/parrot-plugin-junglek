#!/usr/bin/env python3
"""silent.py MAME.wav CART.f32@RATE -- whether a run is silent in MAME
(after samplecmp's 20 Hz high-pass, from 1 s, under -80 dBFS) and, if it
is, in the cart's samples too. Exit 0: silent in both; 1: silent in MAME
only; 2: MAME's isn't silent (compare them with tools/samplecmp.py)."""
import math
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools"))
import samplecmp  # noqa: E402


def level(spec):
    s = samplecmp.read(spec)
    y = samplecmp.highpass(s.x, 20.0, s.rate)
    y = y[int(s.rate):]
    return math.sqrt(samplecmp.dot(y, y) / max(len(y), 1))


def main():
    mame, cart = level(sys.argv[1]), level(sys.argv[2])
    db = lambda v: f"{20 * math.log10(v):.1f} dBFS" if v > 0 else "nothing"
    if mame >= 1e-4:
        sys.exit(2)
    print(f"silent after the high-pass: MAME {db(mame)}, the cart {db(cart)}")
    sys.exit(0 if cart < 1e-4 else 1)


main()

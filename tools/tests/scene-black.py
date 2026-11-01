#!/usr/bin/env python3
"""Check that a comm screenshot actually shows its scene art.

Some conversations draw their full-screen backdrop at the wrong offset (wrong
.ani hotspot for the campaign's art scale), which looks like a big black
rectangle behind the alien. This measures how much of the scene area (the top
part of the comm window, above the reply panel) is black.

Usage: tools/tests/scene-black.py <png> [--max-black 0.60] [--width 972]
Prints: black=<fraction> (and exits 1 when above the threshold).
"""
import argparse
import importlib.util
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent


def load_reader():
    spec = importlib.util.spec_from_file_location(
            "asm", ROOT / "tools" / "assemble-campaign-content.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod._read_png


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("png")
    ap.add_argument("--max-black", type=float, default=0.60)
    ap.add_argument("--width", type=int, default=972,
                    help="comm window width (SIS_SCREEN_WIDTH)")
    ap.add_argument("--scene-height", type=int, default=430)
    args = ap.parse_args()

    read_png = load_reader()
    w, h, rows = read_png(args.png)
    sw = min(args.width, w)
    sh = min(args.scene_height, h)

    black = total = 0
    for y in range(sh):
        row = rows[y]
        for x in range(sw):
            r, g, b, a = row[x*4:x*4+4]
            total += 1
            if a == 0 or (r + g + b) < 48:
                black += 1

    frac = black / total if total else 1.0
    print("black=%.3f (%dx%d of %dx%d)" % (frac, sw, sh, w, h))
    return 1 if frac > args.max_black else 0


if __name__ == "__main__":
    sys.exit(main())

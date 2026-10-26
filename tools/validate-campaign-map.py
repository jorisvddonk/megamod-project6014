#!/usr/bin/env python3
"""Validate the campaign starmap against StarmapJS's p6014 data.

Usage: tools/validate-campaign-map.py <path-to-StarmapJS>/src/data/map_p6014.js
Exits non-zero if any StarmapJS star coordinate is missing from the campaign map.
"""
import pathlib, re, sys

def main():
    js_path = pathlib.Path(sys.argv[1]).expanduser()
    js = js_path.read_text()
    pairs = {(round(float(x) * 10), round(float(y) * 10))
             for x, y in re.findall(
                 r'"x":"\s*(-?\d+(?:\.\d+)?)"\s*,\s*"y":"\s*(-?\d+(?:\.\d+)?)"', js)}

    src = pathlib.Path(__file__).resolve().parent.parent / "src/uqm/campaign6014/plandata.c"
    text = src.read_text()
    i = text.index("STAR_DESC starmap_array[]")
    block = text[i:text.index("};", i)]
    campaign = {(int(x), int(y)) for x, y in re.findall(
        r"\{\{\s*(-?\d+)\s*,\s*(-?\d+)\s*\}", block)}

    missing = sorted(pairs - campaign)
    print(f"StarmapJS p6014 stars: {len(pairs)}")
    print(f"campaign starmap stars: {len(campaign)}")
    print(f"exact coordinate matches: {len(pairs & campaign)}")
    print(f"missing from campaign: {len(missing)}")
    for pt in missing[:10]:
        print("  missing:", pt)
    return 1 if missing else 0

if __name__ == "__main__":
    sys.exit(main())

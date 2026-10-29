#!/usr/bin/env python3
"""Compare solar-system generation with real Project 6014.

Both builds carry an env-triggered dump (`P6014_SOLSYS_DUMP=1`) that runs the
same steps as entering a system - seed the RNG from the star's universe
coordinates, draw the sun's seed, call the system's generatePlanets - for every
star, and prints one line per system:

  star=<index> seed=<rng seed> planets=<n> [<i>:<type> r<radius> m<moons> ...]

p6014 also prints the per-planet rand_seed (s<seed>), which determines the
planet's surface characteristics.

Usage:
  tools/compare-solsys.py P6014_BIN CAMPAIGN_BIN \
      [--p6014-args "--contentdir=..."] [--campaign-args "-n ..."]

Example:
  tools/compare-solsys.py ~/projects/project6014/sc2/p6014 \\
      build-p6014/Project6014Debug \\
      --p6014-args "--contentdir=~/projects/project6014/sc2/content" \\
      --campaign-args "-n ~/projects/megamod-content-p6014"

Exit status is 0 when every star matches, 1 otherwise.
"""

import argparse
import os
import pathlib
import re
import shlex
import subprocess
import sys
import tempfile

PREFIX = "p6014solsys: "


def normalise(line):
    line = line.strip()
    if not line.startswith(PREFIX):
        return None
    line = line[len(PREFIX):]
    line = re.sub(r"npt=\d+ ", "", line)
    m = re.match(r"star=(\d+) (.*)", line)
    if m:
        return int(m.group(1)), ("system", re.sub(r"\s+", " ", m.group(2)))
    m = re.match(r"moon:(\d+)/(\d+) (.*)", line)
    if m:
        return int(m.group(1)), ("moons:%s" % m.group(2),
                                 re.sub(r"\s+", " ", m.group(3)))
    return None


def run(binary, args, timeout):
    """Run one build's dump and return {star index: layout string}."""
    env = dict(os.environ)
    env["P6014_SOLSYS_DUMP"] = "1"
    out = subprocess.run([binary] + args, env=env, timeout=timeout,
                         stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    systems = {}
    for line in out.stdout.decode("utf8", "replace").splitlines():
        item = normalise(line)
        if item:
            key, (kind, value) = item
            systems.setdefault(key, {})[kind] = value
    return systems


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("p6014", help="path to the p6014 binary")
    ap.add_argument("campaign", help="path to the campaign build")
    ap.add_argument("--p6014-args", default="",
                    help="arguments for the p6014 binary (shell syntax)")
    ap.add_argument("--campaign-args", default="",
                    help="arguments for the campaign binary (shell syntax)")
    ap.add_argument("--timeout", type=int, default=180)
    args = ap.parse_args()

    ref = run(args.p6014, shlex.split(args.p6014_args), args.timeout)
    port = run(args.campaign, shlex.split(args.campaign_args), args.timeout)
    if not ref or not port:
        print("no dump output; is P6014_SOLSYS_DUMP supported by both builds?",
              file=sys.stderr)
        return 2

    missing = sorted(set(ref) - set(port))
    extra = sorted(set(port) - set(ref))
    differing = [i for i in sorted(ref) if i in port and ref[i] != port[i]]

    for i in differing[:10]:
        print(f"star {i}:")
        for kind in sorted(set(ref[i]) | set(port[i])):
            if ref[i].get(kind) != port[i].get(kind):
                print(f"  {kind}: p6014 {ref[i].get(kind)}")
                print(f"  {kind}: campaign {port[i].get(kind)}")
    if missing:
        print("missing in campaign:", missing[:20])
    if extra:
        print("only in campaign:", extra[:20])

    total = len(set(ref) & set(port))
    print(f"{total - len(differing)}/{total} systems identical "
          f"({len(missing)} missing, {len(extra)} extra)")
    return 0 if not differing and not missing else 1


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Audit structural gaps in the Project 6014 campaign port.

The campaign build keeps MegaMod's engine and swaps in p6014 campaign-layer
sources. Every file p6014 changed but which is *not* swapped silently keeps
MegaMod behaviour, and every dialogue p6014 does not ship falls back to
MegaMod text. This tool reports both classes so they are tracked instead of
rediscovered one crash at a time.

Usage:
  tools/audit-campaign-gaps.py
  tools/audit-campaign-gaps.py --p6014 ~/projects/project6014 \
      --mm . --content ~/projects/megamod-content
"""

import argparse
import difflib
import pathlib
import re
import sys
import zipfile

# Files that legitimately differ and are reviewed/deliberately not swapped:
# engine files MegaMod owns, or files whose p6014 delta is cosmetic.
MM_OWNED = {
    "battle.c", "battlecontrols.h", "border.c", "cleanup.c", "clock.c",
    "cnctdlg.c", "collide.h", "colors.h", "confirm.c", "cons_res.c",
    "controls.h", "cyborg.c", "displist.h", "flash.c", "fmv.c", "gameinp.c",
    "gameopt.c", "getchar.c", "gravity.c", "load.c", "loadship.c", "master.c",
    "menu.c", "menustat.h", "misc.c", "oscill.c", "pickship.c", "process.c",
    "save.c", "settings.c", "setup.c", "setupmenu.c", "shipstat.c",
    "shipyard.c", "sounds.c", "starcon.c", "state.c", "status.c", "tactrans.c",
    "trans.c", "uqmdebug.c", "util.c", "velocity.c", "weapon.c",
    "coderes.h", "ifontres.h", "igfxres.h", "imusicre.h", "isndres.h",
    "istrtab.h", "nameref.h", "resinst.h", "shipcont.h", "units.h",
}

# Story/campaign layer files worth porting (or at least reviewing) when they
# differ. status is filled in by the audit based on the campaign build.
STORY_FILES = [
    "starbase.c", "grpinfo.c", "ipdisp.c", "init.c", "sis.c", "intel.c",
    "outfit.c", "pickmele.c", "plandata.c", "planets/scan.c",
    "planets/planets.c", "planets/plangen.c", "planets/solarsys.c",
    "planets/orbits.c", "planets/report.c", "planets/lander.c",
    "planets/surface.c", "planets/devices.c", "planets/cargo.c",
    "planets/generate/gensol.c", "planets/generate/gensyr.c",
    "planets/generate/gensly.c", "planets/generate/genchmmr.c",
    "planets/generate/genvux.c", "planets/generate/genorz.c",
    "planets/generate/genthrad.c",
]

COMM_MODULES = [
    "androsynth", "arilou", "blackur", "chmmr", "comandr", "druuge", "human",
    "ilwrath", "lurg", "melnorm", "mycon", "orz", "pkunk", "rebel", "shofixt",
    "shofixticolony", "slaverace", "slyhome", "slyland", "spahome", "spathi",
    "starbas", "supox", "syreen", "syreenbase", "syreenhome", "thradd",
    "transport", "umgah", "urquan", "utwig", "vux", "yehat", "yehatpkunk",
    "zoqfot",
]

# Modules known to need deeper ports than the mechanical comm port.
DEFERRED = {
    "starbas": "needs the p6014 device enum (ARTIFACT_*/BLACK_ORB/... )",
    "pkunk": "uses the p6014 conversation manager (conversation.c, glib)",
}


def parse_rmp(text):
    d = {}
    for line in text.splitlines():
        line = line.strip()
        if "=" in line and not line.startswith("#"):
            k, v = line.split("=", 1)
            d[k.strip()] = v.strip()
    return d


def similarity(a: pathlib.Path, b: pathlib.Path):
    if not a.exists() or not b.exists():
        return None
    sm = difflib.SequenceMatcher(None, a.read_text(errors="ignore").splitlines(),
                                 b.read_text(errors="ignore").splitlines())
    return sm.ratio()


def campaign_swaps(mm: pathlib.Path):
    makeinfo = (mm / "src/uqm/Makeinfo").read_text()
    m = re.search(r"uqm_CFILES=\$\(echo .*sed '(.*?)'", makeinfo, re.S)
    swapped = set()
    if m:
        swapped = set(re.findall(r"\\?([a-z0-9_]+)\.c", m.group(1)))
    campaign = mm / "src/uqm/campaign6014"
    if campaign.is_dir():
        swapped |= {p.name for p in campaign.glob("*.c")}
    return swapped


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--p6014", default=str(pathlib.Path.home() /
                                           "projects/project6014"))
    ap.add_argument("--mm", default=".")
    ap.add_argument("--content", default=str(pathlib.Path.home() /
                                             "projects/megamod-content"))
    ap.add_argument("--comm-out", default="src/uqm/campaign6014/comm")
    args = ap.parse_args()

    p6 = pathlib.Path(args.p6014) / "sc2/src/uqm"
    mm = pathlib.Path(args.mm)
    comm_out = mm / args.comm_out

    print("Project 6014 campaign port — structural gap audit\n")

    # ---- 1. conversation modules -------------------------------------
    commglue = (mm / "src/uqm/commglue.c").read_text()
    routed = set(re.findall(r"return p6014_init_(\w+?)_comm \(\)", commglue))
    # init names don't always match module dirs; map via ported sources
    ported = set()
    if comm_out.is_dir():
        ported = {p.name for p in comm_out.iterdir() if p.is_dir()}

    print("1. Conversation modules")
    print(f"   {'module':16} {'similarity':>10}  status")
    for m in COMM_MODULES:
        src = p6 / "comm" / m
        cfiles = sorted(src.glob("*.c"))
        if not cfiles:
            continue
        sm = similarity(cfiles[0], mm / "src/uqm/comm" / m / cfiles[0].name)
        if sm is None:
            status = "no MegaMod counterpart"
        elif sm >= 0.96:
            status = "ok (MegaMod module is equivalent)"
        elif m in ported:
            status = "ok (p6014 module ported)"
        elif m in DEFERRED:
            status = f"DEFERRED (OG behaviour): {DEFERRED[m]}"
        else:
            status = "GAP: p6014 rewrote it but campaign uses MegaMod"
        print(f"   {m:16} {sm if sm is not None else '-':>10}  {status}")

    # ---- 2. dialogue text availability --------------------------------
    print("\n2. Dialogue text p6014 does not ship (falls back to MegaMod)")
    p6content = pathlib.Path(args.p6014) / "sc2/content"
    rmp = parse_rmp((p6content / "uqm.rmp").read_text(errors="ignore"))
    missing = []
    for k, v in sorted(rmp.items()):
        if not k.endswith(".dialogue"):
            continue
        path = v.split(":", 1)[-1]
        if not (p6content / path).exists():
            missing.append((k, path))
    for k, path in missing:
        print(f"   {k:28} {path}")
    if not missing:
        print("   (none)")

    # ---- 3. story-layer source files ---------------------------------
    print("\n3. Story-layer sources that differ from MegaMod")
    swapped = campaign_swaps(mm)
    for rel in STORY_FILES:
        a = p6 / rel
        b = mm / "src/uqm" / rel
        sm = similarity(a, b)
        if sm is None:
            print(f"   {rel:34} only in p6014")
            continue
        name = pathlib.PurePath(rel).name
        if sm >= 0.995:
            continue
        base = pathlib.PurePath(rel).name
        if base in swapped or str(pathlib.PurePath(rel)) in swapped:
            state = "swapped (p6014 code runs)"
        elif base in MM_OWNED:
            state = "MegaMod-owned"
        else:
            state = f"DIFF {sm:.2f}: review p6014 delta"
        print(f"   {rel:34} {state}")

    # ---- 4. content ids p6014 relies on but does not ship ------------
    print("\n4. Conversation ids used by ported modules")
    for m in sorted(ported):
        resinst = comm_out / m / "resinst.h"
        if not resinst.exists():
            continue
        ids = re.findall(r'"([a-z0-9._]+)"', resinst.read_text())
        dial = [i for i in ids if i.endswith(".dialogue")]
        for d in dial:
            path = rmp.get(d, "").split(":", 1)[-1]
            have = (p6content / path).exists() if path else None
            flag = "p6014 text" if have else "MegaMod text (index order must match)"
            print(f"   {m:16} {d:28} {flag}")

    # ---- 5. numeric gamestring offsets in campaign sources ----------
    print("\n5. Numeric GAME_STRING offsets in campaign sources")
    camp = mm / "src/uqm/campaign6014"
    hits = 0
    for f in sorted(camp.rglob("*.c")):
        for i, line in enumerate(f.read_text(errors="ignore").splitlines(), 1):
            if re.search(r"GAME_STRING\s*\(", line):
                print(f"   {f.relative_to(camp)}:{i}: {line.strip()[:90]}")
                hits += 1
    if not hits:
        print("   (none)")
    print("   (MegaMod's gamestrings insert entries mid-section: verify each"
          " numeric offset or switch it to p6014_game_string().")

    print("\nLegend: GAP/DEFERRED entries keep original (MegaMod) behaviour.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

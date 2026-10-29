#!/usr/bin/env python3
"""Port a Project 6014 comm module onto the MegaMod LOCDATA layout.

Project 6014's race comm sources were written against the 0.7 LOCDATA layout
(separate AlienAltSong/AlienSongFlags fields, "../commall.h" relative
includes). MegaMod's LOCDATA has an embedded ALT_RESOURCE struct instead.
Rather than re-author every conversation, mechanically translate the p6014
sources into src/uqm/campaign6014/comm/<module>/ and wire them up behind
P6014_CAMPAIGN.

Usage:
  tools/port-p6014-comm.py --p6014 ~/projects/project6014 \
      --out src/uqm/campaign6014/comm mod [mod ...]
"""

import argparse
import pathlib
import re
import sys

# module dir name in p6014's source tree
MODULES = {
    "androsynth": "androsynth",
    "arilou": "arilou",
    "blackur": "blackur",
    "chmmr": "chmmr",
    "comandr": "comandr",
    "druuge": "druuge",
    "human": "human",
    "ilwrath": "ilwrath",
    "lurg": "lurg",
    "melnorm": "melnorm",
    "mycon": "mycon",
    "orz": "orz",
    "pkunk": "pkunk",
    "rebel": "rebel",
    "shofixt": "shofixt",
    "shofixticolony": "shofixticolony",
    "slaverace": "slaverace",
    "slyhome": "slyhome",
    "slyland": "slyland",
    "spahome": "spahome",
    "spathi": "spathi",
    "starbas": "starbas",
    "supox": "supox",
    "syreen": "syreen",
    "syreenbase": "syreenbase",
    "syreenhome": "syreenhome",
    "thradd": "thradd",
    "transport": "transport",
    "umgah": "umgah",
    "urquan": "urquan",
    "utwig": "utwig",
    "vux": "vux",
    "yehat": "yehat",
    "yehatpkunk": "yehatpkunk",
    "zoqfot": "zoqfot",
}

CONV_RE = re.compile(r"^\s*([A-Z][A-Z0-9_]*_CONVERSATION)\s*,\s*/\*\s*AlienConv", re.M)
INIT_RE = re.compile(r"\binit_([a-z0-9_]+?)_comm\b")
BARE_INCLUDE_RE = re.compile(r'^#include "([^"/]+\.h)"\s*$')


def port_module(p6014: pathlib.Path, outroot: pathlib.Path, mod: str) -> dict:
    src = p6014 / "sc2/src/uqm/comm" / MODULES[mod]
    cfiles = sorted(src.glob("*.c"))
    if not cfiles:
        raise SystemExit(f"no .c in {src}")
    cfile = cfiles[0]
    text = cfile.read_text()

    m = CONV_RE.search(text)
    if not m:
        raise SystemExit(f"{cfile}: no AlienConv found")
    conv = m.group(1)

    init_names = set(INIT_RE.findall(text))
    init_names = {n for n in init_names}
    if len(init_names) != 1:
        print(f"  ! {mod}: ambiguous init names {init_names}", file=sys.stderr)
    old_init = f"init_{sorted(init_names)[0]}_comm"
    new_init = f"p6014_{old_init}"

    # descriptor: fold AlienAltSong + AlienSongFlags into mm's AltRes struct
    def fold_alt(match):
        alt, flags = match.group(1).strip(), match.group(2).strip()
        return ("\t{\n"
                "\t\tNULL_RESOURCE, /* AlienAltFrame */\n"
                "\t\tNULL_RESOURCE, /* AlienAltColorMap */\n"
                f"\t\t{alt}, /* AlienAltSong */\n"
                "\t}, /* AltRes */\n")

    text = re.sub(
        r"^\t(.+?),\s*/\*\s*AlienAltSong.*?\*/\s*\n"
        r"\t(.+?),\s*/\*\s*AlienSongFlags.*?\*/\s*\n",
        fold_alt, text, flags=re.M)

    # assignments to the separate 0.7 fields
    text = re.sub(r"\.AlienAltSongRes\b", ".AltRes.AlienSongRes", text)
    text = re.sub(r"^\s*\w+\.AlienSongFlags[^\n]*\n", "", text, flags=re.M)
    text = re.sub(r"^\s*\w+\.AlienAltSong\b[^\n]*\n", "", text, flags=re.M)

    # includes
    text = text.replace('#include "../commall.h"',
                        '#include "uqm/comm/commall.h"')
    text = text.replace('#include "commall.h"',
                        '#include "uqm/comm/commall.h"')
    text = text.replace('#include "resinst.h"',
                        f'#include "uqm/campaign6014/comm/{mod}/resinst.h"')
    text = text.replace('#include "strings.h"',
                        f'#include "uqm/campaign6014/comm/{mod}/strings.h"')

    def fix_include(match):
        name = match.group(1)
        if name.startswith(("uqm/", "libs/")):
            return match.group(0)
        return f'#include "uqm/{name}"'

    text = BARE_INCLUDE_RE.sub(fix_include, text)

    # compat header for P6014_LOG / RES_SIS_SCALE / helpers
    text = re.sub(r"(^#include [^\n]*\n)(?![\s\S]*^#include [^\n]*\n)",
                  lambda mm_: mm_.group(1) + '#include "uqm/campaign6014/compat.h"\n',
                  text, count=1, flags=re.M)

    text = re.sub(r"\b" + old_init + r"\b", new_init, text)

    # log line at init entry
    text = re.sub(rf"({re.escape(new_init)}\s*\((?:void)?\)\s*\n\{{\n)",
                  rf'\1\tP6014_LOG ("comm: {new_init}");\n', text, count=1)

    outdir = outroot / mod
    outdir.mkdir(parents=True, exist_ok=True)
    (outdir / cfile.name).write_text(text)
    for header in ("resinst.h", "strings.h"):
        h = src / header
        if h.exists():
            (outdir / header).write_text(h.read_text())

    return {"mod": mod, "cfile": cfile.name, "conv": conv,
            "init": new_init, "headers": [
                h for h in ("resinst.h", "strings.h") if (src / h).exists()]}


def write_makeinfos(outroot: pathlib.Path, results):
    outroot.mkdir(parents=True, exist_ok=True)
    subdirs = sorted({r["mod"] for r in results})
    (outroot / "Makeinfo").write_text(
        f'uqm_SUBDIRS="{" ".join(subdirs)}"\n')
    for r in results:
        (outroot / r["mod"] / "Makeinfo").write_text(
            f'uqm_CFILES="{r["cfile"]}"\n'
            f'uqm_HFILES="{" ".join(r["headers"])}"\n')


def write_routes(outroot: pathlib.Path, results):
    lines = ["/* Generated by tools/port-p6014-comm.py — do not edit. */",
             "#ifdef P6014_CAMPAIGN",
             "#define P6014_COMM_ROUTES(P6014_CASE, ...) \\"]
    rows = sorted((r["conv"], r["init"]) for r in results)
    for i, (conv, init) in enumerate(rows):
        sep = "" if i == len(rows) - 1 else " \\"
        lines.append(f"\tP6014_CASE ({conv}, {init}){sep}")
    lines.append("#endif")
    (outroot / "port_routes.h").write_text("\n".join(lines) + "\n")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--p6014", default=str(pathlib.Path.home() /
                                           "projects/project6014"))
    ap.add_argument("--out", default="src/uqm/campaign6014/comm")
    ap.add_argument("modules", nargs="*")
    args = ap.parse_args()

    outroot = pathlib.Path(args.out)
    mods = args.modules or list(MODULES)
    results = []
    for mod in mods:
        r = port_module(pathlib.Path(args.p6014), outroot, mod)
        print(f"  ported {mod}: {r['cfile']} conv={r['conv']} init={r['init']}")
        results.append(r)
    write_makeinfos(outroot, results)
    write_routes(outroot, results)


if __name__ == "__main__":
    main()

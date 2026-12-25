#!/usr/bin/env python3
"""Verify that every resource id a module references actually resolves.

The campaign mixes MegaMod code/content with ported p6014 modules. A module
can compile and link yet fail at runtime because one of its resource ids is
not defined by any loaded index (or points at a missing file) - that is how
the Explorer ship failed to build and combat dropped back to the menu.

Scans resinst.h / istrab headers under a source directory for quoted resource
ids, then checks the assembled campaign content:

  * the id is defined by one of the content indices, and
  * the file it points at exists in the content tree (or the MegaMod zip).

Usage:
  tools/check-resource-ids.py --content ~/projects/megamod-content-p6014 \
      src/uqm/ships/sis_ship src/uqm/campaign6014/comm/chmmr
"""

import argparse
import pathlib
import re
import sys
import zipfile

# resource types whose value is a file path
FILE_TYPES = {"GFXRES", "FONTRES", "MUSICRES", "SOUNDRES", "BINTAB", "STRTAB",
              "CONVERSATION", "SCRIPT", "COLORMAP"}
ID_RE = re.compile(r'"([a-z0-9][a-z0-9._]+)"')


def load_content(content: pathlib.Path):
    """Return {id: (type, path)} merged from all indices, plus file names."""
    entries = {}
    files = set()
    order = []

    # root *.rmp first, then addons (last index wins, like the engine)
    for rmp in sorted(content.glob("*.rmp")):
        order.append(rmp)
    for rmp in sorted(content.glob("addons/*/*.rmp")):
        order.append(rmp)

    for rmp in order:
        for line in rmp.read_text(errors="ignore").splitlines():
            line = line.strip()
            if "=" not in line or line.startswith("#"):
                continue
            key, value = line.split("=", 1)
            entries[key.strip()] = value.strip()

    # files visible in the content tree
    import os
    for root, dirs, names in os.walk(content, followlinks=True):
        rel = os.path.relpath(root, content)
        for n in names:
            files.add(n if rel == "." else os.path.join(rel, n))
        if rel != ".":
            files.add(rel)  # directory-based resources (fonts, art sheets)

    # plus packaged content
    for pkg in sorted(content.glob("packages/*.uqm")) + sorted(
            content.glob("addons/*.uqm")):
        try:
            with zipfile.ZipFile(pkg) as z:
                for name in z.namelist():
                    if name.endswith(".rmp"):
                        for line in z.read(name).decode(
                                "utf-8", "ignore").splitlines():
                            line = line.strip()
                            if "=" in line and not line.startswith("#"):
                                k, v = line.split("=", 1)
                                entries.setdefault(k.strip(), v.strip())
                    files.add(name)
        except zipfile.ZipFile:
            continue
    return entries, files


def check(dirs, entries, files):
    problems = []
    for d in dirs:
        root = pathlib.Path(d)
        headers = list(root.rglob("resinst.h")) + list(root.rglob("iresrc.h"))
        seen = set()
        for h in headers:
            text = h.read_text(errors="ignore")
            # Strip #include directives/comments so quoted header names such as
            # "icode.h" are not mistaken for resource ids.
            text = "\n".join(
                line for line in text.splitlines()
                if not line.lstrip().startswith(("#include", "//", "/*", "*")))
            for m in ID_RE.finditer(text):
                rid = m.group(1)
                if rid in seen or "." not in rid:
                    continue
                seen.add(rid)
                value = entries.get(rid)
                if value is None:
                    problems.append((str(h), rid, "undefined id"))
                    continue
                if ":" not in value:
                    continue
                rtype, path = value.split(":", 1)
                path = path.strip()
                # CONVERSATION values can append voice/ts paths with colons:
                # CONVERSATION:base/comm/x/x.txt:addons/voice/x/:x.ts
                if rtype == "CONVERSATION" and ":" in path:
                    path = path.split(":", 1)[0].strip()
                if rtype in FILE_TYPES and not (
                        path in files
                        or any(f.startswith(path + "/") for f in files)):
                    problems.append((str(h), rid, f"missing file {path}"))
    return problems


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--content", required=True)
    ap.add_argument("dirs", nargs="+")
    args = ap.parse_args()

    content = pathlib.Path(args.content).expanduser()
    entries, files = load_content(content)
    problems = check(args.dirs, entries, files)

    if not problems:
        print(f"ok: all resource ids referenced by {len(args.dirs)} module(s) "
              f"resolve ({len(entries)} ids in content)")
        return 0

    print(f"{len(problems)} unresolved resource reference(s):")
    for h, rid, why in problems:
        print(f"  {h}: {rid} -> {why}")
    return 1


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Audit the assembled Project 6014 campaign content for SD art used in HD.

The campaign deliberately overrides a lot of MegaMod art.  Some of those
overrides are 1x (SD) art while the game is running in an HD mode, which shows
up as chunky or undersized graphics -- and, until now, was only found by eye.
This tool derives the answer from frame sizes instead of guessing:

  * replay the resource-index load order the engine uses (setup.c /
    loadIndices()) for SD (`resolutionfactor = 0`) and HD (`mm-hd` +
    `p6014-hd`, `resolutionfactor = 2`);
  * resolve every id the campaign supplies art for to the file the engine
    would load, and measure its first animation frame;
  * compare that size with the three art scales that exist for the id:
      - MegaMod classic art  (`~/projects/megamod-content`, base package),
      - MegaMod HD art       (`mm-0.8.5-hd-content.uqm`, mm-hd addon),
      - the campaign's own 1x art (p6014 `base/`) and its 2x/4x packs
        (p6014 `addons/hires2x`, `addons/hires4x`);
  * classify the source as HD / 2x / SD and flag SD-in-HD.

The classification is relative, not a magic constant: an id whose MegaMod art
is 7x13 in classic and 52x52 in HD is *expected* to be ~52x52 in HD; one whose
campaign 1x art is 243x187 is expected to be ~4x that.  The thresholds used
are listed in the report so the numbers can be checked by hand.

Numbered ids (`graphics.life.26`, `graphics.energy.12`, ...) are audited one by
one, and a blanket allow-list pattern cannot hide a member whose own p6014 4x
art exists: that is a hard finding (see the report's *Method and numbers*).

Deliberate exceptions (tiny icons that are meant to be small, art drawn at a
different native scale) live in ALLOWLIST below; each entry needs a reason.

Usage:
  tools/audit-hd-content.py                       # audit ~/projects/megamod-content-p6014
  tools/audit-hd-content.py --warn-only           # only warn, exit 0
  tools/audit-hd-content.py --runtime-list <file> # emit the list the game reads

Exit status: 0 when every override is HD or allow-listed, 1 when un-allowed
SD-in-HD entries remain.  --warn-only always exits 0 (used by the assembler).
"""
import argparse
import fnmatch
import pathlib
import posixpath
import re
import struct
import sys
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
HOME = pathlib.Path.home()

DEFAULT_CONTENT = HOME / "projects/megamod-content-p6014"
DEFAULT_MM = HOME / "projects/megamod-content"
DEFAULT_P6014 = HOME / "projects/project6014/sc2/content"

# --- classification thresholds ---------------------------------------------
# An art file "matches" a reference when each axis is within this window of
# the reference's (per-axis) size.  15% covers the rounding and letterboxing
# differences between p6014's and MegaMod's authored frames.
MATCH_LO = 0.85
MATCH_HI = 1.18
# 4x mode: art at least this many times the campaign's 1x art counts as HD.
HD_SCALE_MIN = 3.4
# ... and art at or below this counts as 1x art.
SD_SCALE_MAX = 1.35
# A campaign HD-pack source smaller than this fraction of MegaMod's HD art for
# the same id is "sized like 1x": the pack cannot fill the HD frame.
UNDERSIZED = 0.85
# An entry in p6014's own 2x/4x pack counts as an HD source for that id when it
# is at least this many times the campaign's 1x frame.  p6014 authors a few
# creatures at ~3x instead of exactly 4x (it is still its HD art); a 1x frame
# that was merely copied into the pack is ~1.0x and stays out.
FOURX_PACK_MIN = 2.5

# --- deliberate exceptions -------------------------------------------------
# (id pattern, reason).  Patterns are fnmatch globs.  Allow-listed entries are
# reported (report section 2) but never counted as failures and never warned
# about at runtime: they are art that is *meant* to be small or is drawn at a
# different native scale than MegaMod's frame for the same id.
ALLOWLIST = [
    # (id glob, reason[, allow_1x_with_4x])
    #
    # The third field opts a pattern in to the "1x art is correct here even
    # though the campaign's 4x pack has a bigger version" exception.  It is
    # only for art the engine scales itself; everything else that has 4x art
    # in the campaign's own pack MUST load it, and an allow-list entry cannot
    # hide that (that is how the tiny bio nodes slipped through: a blanket
    # `graphics.life.*` pattern claimed the icons were "1x by design").
    ("graphics.landenemy",
     "Lander enemy blip: 1x4 collision marker, not visible art."),
    ("planet.*",
     "Planet surface stamps: rendered scaled by the planet renderer, so the "
     "source art is 1x for both modes; MegaMod has no HD art for the p6014 "
     "planet types.", True),
    ("credits.background2x",
     "p6014 ships this as its 2x credits backdrop; HD mode loads "
     "credits.background4x (1280x960) instead."),
    ("ship.*.graphics.captain",
     "Captain portraits: p6014's HD captain art is 165x90 where MegaMod's HD "
     "frame is 232x128 (and the player's captain is rebuilt from p6014's "
     "58x32 1x portrait); the shipyard draws them 1:1, so they are HD for the "
     "campaign even though they are below MegaMod's frame budget."),
    ("ship.*.graphics.*",
     "p6014's ships are authored at its own ~3.1-4.4x scale instead of "
     "MegaMod's frame size; the battle/melee engine draws ship sprites at "
     "1:1, so these are HD for the campaign even when they differ from "
     "MegaMod's frame budget for that ship."),
    ("ship.*.icons",
     "Ship picker icons: p6014's icons are HD-sized for its own melee layout."),
    ("ship.*.meleeicons",
     "Melee picker icons: HD-sized for p6014's own melee layout."),
    ("slides.*",
     "p6014 intro slides are authored at 1280x960 (4x) and drawn full-screen."),
    ("comm.*.graphics*",
     "p6014 comm portraits are authored at 4.4x of its 1x portraits (1074x474), "
     "which is HD for the campaign's geometry."),
    ("graphics.precbattleship",
     "Shofixti crash-site wreck, drawn 1:1 in the lander's PlanetSideFrame[1] "
     "slot. p6014 redrew it upright for HD (66x158 from a 42x33 1x frame), so "
     "it is 2.7x the 1x footprint rather than 4x; that is its HD art."),
    ("graphics.life.43",
     "Bio-node icon: p6014's own 4x pack redraws this creature taller "
     "(26x40 from a 10x10 1x frame, 3.2x) instead of a straight 4x scale. "
     "Nothing bigger exists for the id in either pack."),
    ("graphics.life.50",
     "Bio-node icon: p6014's own 4x pack draws this creature at exactly 3x "
     "(60x60 from 20x20) rather than 4x. Nothing bigger exists for the id in "
     "either pack."),
    ("graphics.hyperstars",
     "Hyperspace stars: the campaign's hyper.c (p6014) indexes this set with "
     "its own frame layout (32 frames per colour/type block); MegaMod's HD art "
     "has a different layout, so its indices hit missing frames and nothing is "
     "drawn. p6014's art (~3.1x) is the only art that matches the code.", True),
    ("graphics.hypersuns",
     "Hyperspace suns: same reason as graphics.hyperstars - p6014's 575-frame "
     "layout is what hyper.c indexes.", True),
    ("graphics.hyperholes",
     "Hyperspace portals: same reason as graphics.hyperstars - p6014's "
     "127-frame layout (32 per type/block) is what hyper.c indexes.", True),
    ("graphics.npcbubble",
     "Hyperspace encounter bubble: drawn from the same p6014 set as the star "
     "and portal art the campaign's hyper.c expects.", True),
    ("graphics.orzspace", "p6014-only space; no MegaMod equivalent.", True),
    ("graphics.segue_orzspaceportal",
     "p6014-only transition art; no MegaMod equivalent.", True),
    ("graphics.life.30",
     "Bio-node icon with no 1x reference: p6014's 1x "
     "`base/lander/bio/lifehh.ani` names `lifehh-01.png` (a typo for "
     "`lifehh-001.png`, the frames that exist), so the assembler drops the id "
     "and SD mode has no art for creature 30. HD loads p6014's 47x48 4x "
     "frames, which are correct; the missing SD frame is a p6014 content bug."),
    ("graphics.outfit",
     "The Explorer outfit frame (frame 1) uses p6014's real HD drawing "
     "fitted to MegaMod's 972px window (P6014_HD_RATIO / P6014_HD_POS); frame "
     "0 (the Precursor flagship) and the lander bitmaps are still rebuilt "
     "from p6014's 1x frames, which is why the manifest records the 1x "
     "source."),
    ("graphics.shipyard",
     "The hangar, its two door halves and the power lines (frames 0, 1, 2, "
     "24) use p6014's real HD drawing fitted to MegaMod's window; the ship "
     "names and blueprint thumbnails (frames 3-23) stay rebuilt from 1x "
     "because p6014's HD versions are incomplete."),
    ("graphics.blueprints",
     "Frame 22 (the Explorer blueprint) uses p6014's real HD drawing fitted "
     "to MegaMod's window; the other ship blueprints are rebuilt from "
     "p6014's 10x6 1x frames at 40x24, which is already larger than "
     "MegaMod's own HD art for the id (18x16) and drawn 1:1 in the "
     "shipyard list."),
]

# Resolution-variant ids: p6014 uses RES_CASE() with '<id>', '<id>2x' and
# '<id>4x' and loads exactly one of them per mode.  Classification of the
# variant then compares against the base id's 1x art.
VARIANT_SUFFIXES = ("4x", "2x")


# ---------------------------------------------------------------------------
# image / animation measurement
# ---------------------------------------------------------------------------
def image_size(data):
    """Width/height of a PNG or JPEG byte string, or None."""
    if not data or len(data) < 24:
        return None
    if data[:8] == b"\x89PNG\r\n\x1a\n":
        return struct.unpack(">II", data[16:24])
    if data[:2] == b"\xff\xd8":  # JPEG: walk the marker segments
        i = 2
        while i + 9 < len(data):
            if data[i] != 0xFF:
                i += 1
                continue
            marker = data[i + 1]
            if marker in (0xD8, 0xD9) or 0xD0 <= marker <= 0xD7:
                i += 2
                continue
            seglen = struct.unpack(">H", data[i + 2:i + 4])[0]
            if marker in (0xC0, 0xC1, 0xC2, 0xC3, 0xC5, 0xC6, 0xC7,
                          0xC9, 0xCA, 0xCB, 0xCD, 0xCE, 0xCF):
                h, w = struct.unpack(">HH", data[i + 5:i + 9])
                return (w, h)
            i += 2 + seglen
        return None
    return None


class Tree:
    """A place art paths (as written in an .rmp) can be read from."""

    def __init__(self, name, root=None, zip_path=None, strip=""):
        self.name = name
        self.key = (name, str(root) if root else "", str(zip_path) if zip_path
                    else "", strip)
        self.root = pathlib.Path(root) if root else None
        self.strip = strip
        self._members = {}
        self._zf = None
        if zip_path:
            self.zip_path = pathlib.Path(zip_path)
            self._zf = zipfile.ZipFile(self.zip_path)
            for m in self._zf.namelist():
                self._members[m] = True

    def close(self):
        if self._zf is not None:
            self._zf.close()
            self._zf = None

    def _member(self, path):
        if self.strip and path.startswith(self.strip):
            return path[len(self.strip):]
        return path

    def read(self, path, limit=None):
        if self.root is not None:
            p = self.root / path
            try:
                if p.is_file():
                    with open(p, "rb") as fp:
                        return fp.read() if limit is None else fp.read(limit)
            except OSError:
                pass
        if self._members:
            member = self._member(path)
            if member in self._members:
                try:
                    with self._zf.open(member) as fp:
                        return fp.read() if limit is None else fp.read(limit)
                except (OSError, KeyError):
                    return None
        return None

    def has(self, path):
        if self.root is not None and (self.root / path).is_file():
            return True
        if self._members:
            return self._member(path) in self._members
        return False


_SIZE_CACHE = {}


def art_size(tree, path):
    """First-frame size of the art an .rmp path points at."""
    if not path:
        return None
    if not path.lower().endswith((".ani", ".txt")):
        key = (tree.key, path)
        if key not in _SIZE_CACHE:
            _SIZE_CACHE[key] = image_size(tree.read(path, 4096) or b"")
        return _SIZE_CACHE[key]
    # .ani: first non-blank, non-comment line, first field is the frame image
    for line in (tree.read(path) or b"").decode("utf-8", "ignore").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        frame = line.split()[0]
        fpath = posixpath.join(posixpath.dirname(path), frame)
        key = (tree.key, fpath)
        if key not in _SIZE_CACHE:
            _SIZE_CACHE[key] = image_size(tree.read(fpath, 4096) or b"")
        return _SIZE_CACHE[key]
    return None


# ---------------------------------------------------------------------------
# resource indices
# ---------------------------------------------------------------------------
def parse_rmp(text):
    d = {}
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        k, v = line.split("=", 1)
        d[k.strip()] = v.strip()
    return d


def read_rmp(path):
    try:
        return parse_rmp(pathlib.Path(path).read_text(errors="ignore"))
    except OSError:
        return {}


def read_zip_rmp(zip_path, member):
    with zipfile.ZipFile(zip_path) as z:
        try:
            return parse_rmp(z.read(member).decode("utf-8", "ignore"))
        except KeyError:
            return {}


def gfx_path(value):
    """The file path of a GFXRES entry, or None for other resource types."""
    if not value or ":" not in value:
        return None
    typ, path = value.split(":", 1)
    if typ.strip().upper() != "GFXRES":
        return None
    return path.strip()


def check_index_file(path):
    """Malformed campaign index lines (e.g. two entries glued together)."""
    problems = []
    try:
        lines = pathlib.Path(path).read_text(errors="ignore").splitlines()
    except OSError:
        return problems
    for n, line in enumerate(lines, 1):
        s = line.strip()
        if not s or s.startswith("#"):
            continue
        if "=" not in s:
            problems.append((path, n, "no '=' in entry"))
            continue
        key, value = s.split("=", 1)
        key = key.strip()
        if not key or " " in key or "=" in key:
            problems.append((path, n, f"bad resource id {key!r}"))
        if " = " in value:
            problems.append((path, n,
                             "value contains a second 'id = value' entry "
                             "(missing newline before an append)"))
    return problems


def find_mm(mm_dir):
    base = sorted(mm_dir.glob("packages/mm-*-content.uqm"))
    hd = sorted(mm_dir.glob("addons/mm-*-hd-content.uqm"))
    if not base:
        sys.exit(f"error: no MegaMod base package under {mm_dir}/packages")
    if not hd:
        sys.exit(f"error: no MegaMod HD pack under {mm_dir}/addons")
    return base[0], hd[0]


# ---------------------------------------------------------------------------
# classification
# ---------------------------------------------------------------------------
def scale_of(size, ref):
    """Geometric mean of the axis ratios of two frame sizes."""
    if not size or not ref or not ref[0] or not ref[1]:
        return None
    return ((size[0] / ref[0]) * (size[1] / ref[1])) ** 0.5


def matches(size, ref):
    if not size or not ref or not ref[0] or not ref[1]:
        return False
    return (MATCH_LO <= size[0] / ref[0] <= MATCH_HI
            and MATCH_LO <= size[1] / ref[1] <= MATCH_HI)


def classify(size, refs):
    """Classify a frame size against the known art scales for its id."""
    if not size:
        return "UNKNOWN"
    r1 = scale_of(size, refs["1x"])
    r2 = scale_of(size, refs["2x"])
    rh = scale_of(size, refs["hd"])
    # 1. matches MegaMod's HD frame for this id: that is the HD geometry.
    if matches(size, refs["hd"]):
        return "HD"
    # 2. matches the campaign's own 2x pack (and that is not also 1x/4x art).
    if refs["2x"] and matches(size, refs["2x"]) and r1 and r1 > SD_SCALE_MAX:
        return "2X"
    # 3. relative to the campaign's 1x art.
    if r1 is not None:
        if r1 >= HD_SCALE_MIN:
            return "HD"
        if r1 <= SD_SCALE_MAX:
            return "SD"
        return "2X"
    # 4. no campaign 1x art: fall back to MegaMod's classic art.
    if matches(size, refs["classic"]):
        return "SD"
    if rh is not None:
        if rh < 0.5:
            return "SD"
        if rh >= 0.85:
            return "HD"
    return "UNKNOWN"


def fmt(size):
    return f"{size[0]}x{size[1]}" if size else "-"


# ---------------------------------------------------------------------------
# audit
# ---------------------------------------------------------------------------
def audit(content, mm, p6014):
    mm_base_zip, mm_hd_zip = find_mm(mm)

    # Reference trees: MegaMod classic, MegaMod HD, p6014 source content.
    mm_sd_tree = Tree("mm-classic", zip_path=mm_base_zip)
    mm_hd_tree = Tree("mm-hd", zip_path=mm_hd_zip, strip="addons/")
    p6_tree = Tree("p6014", root=p6014)
    content_tree = Tree("campaign", root=content, zip_path=None)
    # The assembled content mounts MegaMod's zips under its own root:
    mm_sd_in_content = Tree("campaign", zip_path=content / "packages" /
                            mm_base_zip.name)
    mm_hd_in_content = Tree("campaign", zip_path=content / "addons" /
                            mm_hd_zip.name, strip="addons/")

    mm_sd_rmp = read_zip_rmp(mm_base_zip, "uqm.rmp")
    mm_hd_rmp = read_zip_rmp(mm_hd_zip, "mm-hd/mm-hd.rmp")
    p6_1x_rmp = read_rmp(p6014 / "uqm.rmp")
    p6_2x_rmp = read_rmp(p6014 / "addons" / "hires2x" / "hires2x.rmp")
    p6_4x_rmp = read_rmp(p6014 / "addons" / "hires4x" / "hires4x.rmp")

    # Replay the engine's index load order (setup.c): base index + loose
    # content-root indices, then the mm-hd addon, then p6014, then p6014-hd.
    def rmp_list(d):
        return [read_rmp(p) for p in sorted(d.glob("*.rmp"))]

    # What the assembler built each -mmod animation from (HD source = real
    # detail, 1x source = enlarged SD art).  Optional: content assembled
    # before the manifest existed simply has no entries.
    mmod_sources = {}
    manifest = content / "addons" / "p6014-hd" / "mmod-sources.txt"
    if manifest.is_file():
        for line in manifest.read_text(errors="ignore").splitlines():
            if "\t" in line and not line.startswith("#"):
                name, src = line.split("\t", 1)
                mmod_sources[name.strip()] = src.strip()

    root_rmps = rmp_list(content)
    hd_addon_rmps = rmp_list(content / "addons" / "mm-hd") if (
        content / "addons" / "mm-hd").is_dir() else []
    p6_addon_rmps = rmp_list(content / "addons" / "p6014") if (
        content / "addons" / "p6014").is_dir() else []
    p6hd_addon_rmps = rmp_list(content / "addons" / "p6014-hd") if (
        content / "addons" / "p6014-hd").is_dir() else []

    index_problems = []
    for d in (content, content / "addons" / "mm-hd",
              content / "addons" / "p6014", content / "addons" / "p6014-hd"):
        if d.is_dir():
            for p in sorted(d.glob("*.rmp")):
                index_problems += check_index_file(p)

    sd_map = {}
    for d in root_rmps:
        sd_map.update(d)
    sd_map.update(mm_sd_rmp)
    for d in p6_addon_rmps:
        sd_map.update(d)

    hd_map = dict(sd_map)
    # Engine order: mm-hd addon first, then the campaign's p6014-hd-extra
    # (which points the six p6014 ships at p6014's HD art), then p6014, then
    # p6014-hd.  Later indices win.
    hd_map.update(mm_hd_rmp)
    for d in hd_addon_rmps:
        hd_map.update(d)
    for d in p6_addon_rmps:
        hd_map.update(d)
    for d in p6hd_addon_rmps:
        hd_map.update(d)

    def resolve(path):
        """Read a content-root path the way the engine would, with origin."""
        if content_tree.has(path):
            return ("campaign", content_tree)
        if mm_hd_in_content.has(path):
            return ("mm-hd", mm_hd_in_content)
        if mm_sd_in_content.has(path):
            return ("mm-classic", mm_sd_in_content)
        return (None, None)

    ids = sorted({*sd_map, *hd_map, *p6_1x_rmp, *p6_4x_rmp})
    id_set = set(ids)
    ok, sd_in_hd, allowed, sd_only, no_ref = [], [], [], [], []
    runtime = []
    generated = []

    def campaign_1x_size(bid):
        """The best 'campaign 1x art' size known for an id."""
        if bid in p6_1x_rmp:
            s = art_size(p6_tree, gfx_path(p6_1x_rmp[bid]))
            if s:
                return s
        if bid in mm_sd_rmp:
            s = art_size(mm_sd_tree, gfx_path(mm_sd_rmp[bid]))
            if s:
                return s
        return None

    def variant_base(rid):
        for suf in VARIANT_SUFFIXES:
            if rid.endswith(suf) and len(rid) > len(suf):
                return rid[:-len(suf)], suf
        return None, None

    for rid in ids:
        sd_path = gfx_path(sd_map.get(rid))
        hd_path = gfx_path(hd_map.get(rid))
        if not sd_path and not hd_path:
            continue
        sd_origin, sd_tree = resolve(sd_path) if sd_path else (None, None)
        hd_origin, hd_tree = resolve(hd_path) if hd_path else (None, None)
        if sd_origin != "campaign" and hd_origin != "campaign":
            continue  # the campaign does not supply this id at all

        sd_size = art_size(sd_tree, sd_path) if sd_tree else None
        hd_size = art_size(hd_tree, hd_path) if hd_tree else None

        refs = {
            "classic": art_size(mm_sd_tree, gfx_path(mm_sd_rmp.get(rid)))
            if rid in mm_sd_rmp else None,
            "hd": art_size(mm_hd_tree, gfx_path(mm_hd_rmp.get(rid)))
            if rid in mm_hd_rmp else None,
            "1x": art_size(p6_tree, gfx_path(p6_1x_rmp.get(rid)))
            if rid in p6_1x_rmp else None,
            "2x": art_size(p6_tree, gfx_path(p6_2x_rmp.get(rid)))
            if rid in p6_2x_rmp else None,
            "4x": art_size(p6_tree, gfx_path(p6_4x_rmp.get(rid)))
            if rid in p6_4x_rmp else None,
        }
        entry = {
            "id": rid,
            "sd_path": sd_path, "sd_size": sd_size, "sd_origin": sd_origin,
            "hd_path": hd_path, "hd_size": hd_size, "hd_origin": hd_origin,
            "refs": refs,
        }

        if hd_origin != "campaign":
            # HD mode keeps MegaMod's own art here: nothing to audit.
            entry["class"] = "HD"
            entry["why"] = "HD mode uses MegaMod art"
            sd_only.append(entry)
            ok.append(entry)
            continue

        # p6014's RES_CASE() art sets: the bare id is the 1x variant and each
        # mode loads exactly one variant, so the bare id's HD mapping is dead.
        base, suf = variant_base(rid)
        base_1x = None
        if suf:
            base_1x = campaign_1x_size(base)
            refs["1x"] = base_1x or refs["1x"]
            if suf == "2x" and classify(hd_size, refs) == "2X":
                entry["class"] = "2X"
                entry["why"] = (f"2x variant of `{base}` (used at "
                                "resolution factor 1)")
                ok.append(entry)
                continue
        else:
            variants = [s for s in VARIANT_SUFFIXES if rid + s in id_set]
            if variants:
                entry["class"] = "HD"
                entry["why"] = ("1x variant of a RES_CASE art set; HD modes "
                                f"load `{rid}{variants[0]}`")
                ok.append(entry)
                continue

        cls = classify(hd_size, refs)
        # The campaign's own 4x pack: the reference for "HD art exists for
        # this exact id".  A pack entry counts when it is not a 1x frame that
        # got copied into the pack (p6014 authors a few creatures at ~3x).
        # Where MegaMod ships no HD frame (graphics.life.26+ are p6014's own
        # creature types) this is the only HD reference there is.
        ref4 = refs["4x"]
        ref4_scale = scale_of(ref4, refs["1x"]) if ref4 and refs["1x"] else None
        ref4_is_hd = bool(ref4) and (ref4_scale is None
                                     or ref4_scale >= FOURX_PACK_MIN)
        entry["class"] = cls
        entry["generated"] = "-mmod" in posixpath.basename(hd_path or "")
        entry["mmod_source"] = None
        src_size = None
        if entry["generated"]:
            src = mmod_sources.get(posixpath.basename(hd_path))
            if src:
                entry["mmod_source"] = src
                src_size = art_size(p6_tree, src)
                entry["src_size"] = src_size

        reasons = []
        if cls == "SD":
            reasons.append("chosen HD art is 1x-sized")
        elif cls == "2X":
            reasons.append("chosen HD art is 2x-sized in a 4x mode")
        elif cls == "UNKNOWN":
            reasons.append("no size reference to compare against")
        # "The 4x art exists for this exact id but the campaign loads the 1x
        # frame" - the bug class behind the quarter-size lander bio nodes.
        # This is not allow-listable unless the entry opts in (art the engine
        # scales itself), so a blanket pattern cannot hide a whole family
        # (numbered ids such as graphics.life.26 are checked one by one).
        hd_1x_scale = (scale_of(hd_size, refs["1x"])
                       if hd_size and refs["1x"] else None)
        if (ref4_is_hd and hd_1x_scale is not None
                and hd_1x_scale <= SD_SCALE_MAX):
            reasons.insert(0,
                           f"campaign 4x pack has {fmt(ref4)} for this id but "
                           f"HD mode loads its {fmt(hd_size)} 1x art")
            entry["hard4x"] = True
        # "1x art shipped inside the HD pack" trap: the art itself is smaller
        # than MegaMod's HD frame for the id, whether it was chosen directly or
        # rebuilt by the assembler from 1x source art (a rebuild cannot add
        # detail).
        if refs["hd"]:
            if entry["generated"] and src_size:
                rs = scale_of(src_size, refs["hd"])
                if rs is not None and rs < UNDERSIZED:
                    reasons.append(
                        f"generated from 1x source {entry['mmod_source']} "
                        f"({src_size[0]}x{src_size[1]}, {rs:.2f}x of MegaMod "
                        f"HD {refs['hd'][0]}x{refs['hd'][1]})")
            elif hd_size:
                rs = scale_of(hd_size, refs["hd"])
                if rs is not None and rs < UNDERSIZED:
                    reasons.append(
                        f"chosen art is {hd_size[0]}x{hd_size[1]} "
                        f"({rs:.2f}x of MegaMod HD {refs['hd'][0]}x"
                        f"{refs['hd'][1]})")
        if refs["1x"] and hd_size and cls != "UNKNOWN":
            rs = scale_of(hd_size, refs["1x"])
            if rs is not None and rs >= HD_SCALE_MIN and reasons:
                reasons.append(f"rescaled from 1x {refs['1x'][0]}x"
                               f"{refs['1x'][1]}")

        # No HD counterpart at all for a campaign-only resource: nothing to
        # compare against, so it cannot be called SD-in-HD.
        has_counterpart = bool(refs["hd"] or refs["classic"] or refs["2x"]
                               or refs["4x"] or base_1x)
        if not has_counterpart and not reasons:
            entry["why"] = "campaign-only art, no HD counterpart to compare"
            no_ref.append(entry)
            continue

        if reasons:
            entry["why"] = "; ".join(reasons)
            for pattern in ALLOWLIST:
                pat, why = pattern[0], pattern[1]
                allow_1x_with_4x = len(pattern) > 2 and pattern[2]
                if not fnmatch.fnmatch(rid, pat):
                    continue
                if entry.get("hard4x") and not allow_1x_with_4x:
                    # a deliberate exception cannot hide art that the
                    # campaign's own 4x pack proves exists for this id
                    continue
                entry["allowed"] = why
                allowed.append(entry)
                break
            else:
                # Allow-listed exceptions are deliberate, so they are not in
                # the runtime warning list either.
                sd_in_hd.append(entry)
                runtime.append(entry)
        else:
            why = "HD"
            if refs["hd"] and matches(hd_size, refs["hd"]):
                why = (f"{fmt(hd_size)} = MegaMod HD {fmt(refs['hd'])}")
            elif refs["1x"] and hd_size:
                rs = scale_of(hd_size, refs["1x"])
                if rs is not None:
                    why = (f"{rs:.1f}x of campaign 1x {fmt(refs['1x'])}")
            entry["why"] = why
            ok.append(entry)

        if entry.get("generated"):
            generated.append(entry)

    return {
        "ok": ok, "sd_in_hd": sd_in_hd, "allowed": allowed,
        "sd_only": sd_only, "runtime": runtime, "no_ref": no_ref,
        "generated": generated,
        "index_problems": index_problems,
        "content": content,
        "mm_base_zip": mm_base_zip, "mm_hd_zip": mm_hd_zip,
    }


# ---------------------------------------------------------------------------
# output
# ---------------------------------------------------------------------------
def write_report(path, res):
    ok = res["ok"]
    bad = res["sd_in_hd"]
    allowed = res["allowed"]
    sd_only = res["sd_only"]
    no_ref = res["no_ref"]

    def size_cell(e, which):
        return fmt(e[which + "_size"]) if e.get(which + "_size") else "-"

    hd_direct = [e for e in ok if e.get("hd_origin") == "campaign"]
    total = len(ok) + len(bad) + len(allowed) + len(no_ref)

    lines = []
    a = lines.append
    a("# HD content audit\n")
    a("Generated by `tools/audit-hd-content.py` (run it again after changing "
      "art or the assembler). It audits the **assembled** campaign content "
      "produced by `tools/assemble-campaign-content.py` "
      "(`~/projects/megamod-content-p6014` by default) against MegaMod "
      "0.8.5's classic and HD art and p6014's own 1x/2x/4x art.\n")
    a("A row is *SD-in-HD* when the art the campaign supplies in HD mode "
      "(resolution factor 2) is 1x-sized, when it is smaller than MegaMod's "
      "HD frame for the same id, or when the assembler rebuilt it from p6014's "
      "1x art, so the game shows chunky/undersized art while an HD mode is "
      "active.\n")

    a("## Summary\n")
    a(f"- resource ids the campaign supplies art for: {total}")
    a(f"- HD (or MegaMod art kept): {len(hd_direct)}")
    a(f"- overridden in SD only (HD keeps MegaMod art): {len(sd_only)}")
    a(f"- campaign-only art with no HD counterpart to compare: {len(no_ref)}")
    a(f"- **SD-in-HD, needs fixing: {len(bad)}**")
    a(f"- SD-in-HD, allow-listed deliberate exceptions: {len(allowed)}\n")

    a("## 1. SD-in-HD (needs fixing or an allow-list entry)\n")
    if not bad:
        a("Nothing: every campaign HD override is HD-sized.\n")
    else:
        a("| id | HD frame (chosen art) | source | 1x art | p6014 HD pack | "
          "MegaMod HD | why |")
        a("| --- | --- | --- | --- | --- | --- | --- |")
        for e in bad:
            r = e["refs"]
            a(f"| `{e['id']}` | {size_cell(e, 'hd')} | `{e['hd_path']}` | "
              f"{fmt(r['1x'])} | {fmt(r['4x'] or r['2x'])} | "
              f"{fmt(r['hd'])} | {e['why']} |")
        a("")

    a("## 2. Allow-listed exceptions (deliberate)\n")
    a("These are reported by the tool but never fail the audit and never warn "
      "at runtime. Each entry needs a reason in `ALLOWLIST` in "
      "`tools/audit-hd-content.py`.\n")
    if not allowed:
        a("None.\n")
    else:
        groups = {}
        for e in allowed:
            for pattern in ALLOWLIST:
                pat, why = pattern[0], pattern[1]
                if fnmatch.fnmatch(e["id"], pat):
                    groups.setdefault((pat, why), []).append(e)
                    break
        a("| allow-list pattern | ids | example (HD frame) | why it is "
          "allowed |")
        a("| --- | --- | --- | --- |")
        for (pat, why), items in groups.items():
            ex = sorted(items, key=lambda x: x["id"])[0]
            a(f"| `{pat}` | {len(items)} | `{ex['id']}` "
              f"({size_cell(ex, 'hd')}) | {why} |")
        a("")

    a("## 3. OK (HD)\n")
    a("| id | HD frame | source | class | why |")
    a("| --- | --- | --- | --- | --- |")
    for e in sorted(hd_direct, key=lambda x: x["id"]):
        a(f"| `{e['id']}` | {size_cell(e, 'hd')} | `{e['hd_path']}` | "
          f"{e['class']} | {e['why']} |")
    a("")

    a("## 4. Campaign-only art with no HD counterpart\n")
    a("The campaign overrides these ids but neither MegaMod pack nor a p6014 "
      "2x/4x pack has art for them, so there is no HD reference to compare "
      "against. Listed for review, not gated.\n")
    if no_ref:
        a("| id | HD frame | source | why |")
        a("| --- | --- | --- | --- |")
        for e in no_ref:
            a(f"| `{e['id']}` | {size_cell(e, 'hd')} | `{e['hd_path']}` | "
              f"{e['why']} |")
        a("")
    else:
        a("None.\n")

    a("## 5. Overridden in SD only\n")
    a("These ids get p6014 art in SD mode; HD mode keeps MegaMod's art, so "
      "there is nothing to audit.\n")
    if sd_only:
        a(", ".join(f"`{e['id']}`" for e in sorted(sd_only,
                                                   key=lambda x: x["id"])))
        a("")
    else:
        a("None.\n")

    a("## 6. Assembler-generated (-mmod) HD art\n")
    a("Art the assembler rescales/rebuilds into MegaMod's HD geometry. The "
      "`built from` column comes from "
      "`addons/p6014-hd/mmod-sources.txt`, which the assembler writes: a 4x "
      "source keeps its detail, a 1x source is only enlarged.\n")
    if res["generated"]:
        a("| id | HD frame | generated file | built from (source frame) | "
          "verdict |")
        a("| --- | --- | --- | --- | --- |")
        for e in sorted(res["generated"], key=lambda x: x["id"]):
            verdict = "SD-in-HD" if e in bad else (
                "allow-listed" if e in allowed else "OK")
            src = "-"
            if e.get("mmod_source"):
                src = f"`{e['mmod_source']}`"
                if e.get("src_size"):
                    src += f" ({fmt(e['src_size'])})"
            a(f"| `{e['id']}` | {size_cell(e, 'hd')} | `{e['hd_path']}` | "
              f"{src} | {verdict} |")
        a("")
    else:
        a("None.\n")

    a("## 7. Numbered-id families\n")
    a("Ids of the form `<family>.<n>` (p6014 numbers its lander life forms, "
      "minerals and energy nodes) are audited **per id**, never by family: a "
      "blanket allow-list on the family would hide a member that fell back to "
      "1x art. Every family the campaign supplies art for is summarised here "
      "so a whole family can be checked at a glance.\n")
    fam = {}
    for e in ok + bad + allowed + no_ref:
        m = re.match(r"^(.+?)\.(\d+)(sml)?$", e["id"])
        if m:
            fam.setdefault(m.group(1), []).append(e)
    if not fam:
        a("None.\n")
    else:
        a("| family | ids | HD | allow-listed | SD-in-HD | bad member |")
        a("| --- | --- | --- | --- | --- | --- |")
        for f, items in sorted(fam.items()):
            n_ok = sum(1 for e in items if e in ok)
            n_al = sum(1 for e in items if e in allowed)
            n_bad = sum(1 for e in items if e in bad)
            worst = ""
            if n_bad:
                worst = ", ".join(f"`{e['id']}` ({fmt(e['hd_size'])})"
                                  for e in sorted(items, key=lambda x: x["id"])
                                  if e in bad)
            a(f"| `{f}.<n>` | {len(items)} | {n_ok} | {n_al} | {n_bad} | "
              f"{worst or '-'} |")
        a("")

    a("## Method and numbers\n")
    a("Sizes are the **first frame** of the `.ani` (or the image itself) as "
      "the engine loads it. Three art scales are derived per id:\n")
    a("- **MegaMod classic** - `uqm.rmp` inside "
      f"`{res['mm_base_zip'].name}`; the SD frame geometry.")
    a("- **MegaMod HD** - `mm-hd/mm-hd.rmp` inside "
      f"`{res['mm_hd_zip'].name}`; the HD frame geometry (mostly exactly 4x "
      "the classic art).")
    a("- **campaign 1x / 2x / 4x** - p6014 `uqm.rmp`, "
      "`addons/hires2x/hires2x.rmp`, `addons/hires4x/hires4x.rmp`.\n")
    a(f"An art file **matches** a reference when each axis is within "
      f"{int(MATCH_LO * 100)}%-{int(MATCH_HI * 100)}% of it. Classification "
      "of the chosen HD art:\n")
    a(f"1. matches MegaMod HD -> **HD**;")
    a(f"2. matches p6014's 2x pack -> **2X**;")
    a(f"3. `size / campaign 1x >= {HD_SCALE_MIN}` -> **HD**, "
      f"`<= {SD_SCALE_MAX}` -> **SD**, in between -> **2X**;")
    a("4. no campaign 1x art: matches MegaMod classic -> **SD**, otherwise "
      "fall back to the MegaMod HD ratio.\n")
    a("`<id>4x` / `<id>2x` are p6014 `RES_CASE()` variants: each mode loads "
      "exactly one of them, so a variant is compared against the base id's "
      "1x art and the bare id's HD mapping is ignored when a variant exists. "
      "Ship and comm art is compared the same way but allowed (see section "
      "2) because p6014 authors it at its own HD scale.\n")
    a("An id is flagged as SD-in-HD when the chosen HD art classifies as SD "
      "or 2X, when it is smaller than "
      f"{int(UNDERSIZED * 100)}% of MegaMod's HD frame (\"1x art in the HD "
      "pack\"), or - for assembler-generated `-mmod` art - when the p6014 "
      "source it was rebuilt from (see `mmod-sources.txt`) is that small, "
      "because resampling 1x art does not add detail.\n")
    a(f"One finding overrides the allow-list: when the campaign's 4x pack has "
      f"an HD entry for an id (>= {FOURX_PACK_MIN}x its 1x art) but HD mode "
      "still loads that id's 1x frame, the row fails even if a pattern "
      "matches, unless the pattern is explicitly marked as art the engine "
      "scales itself. This is what catches quarter-size lander art: the nodes "
      "are drawn 1:1 in the lander's 4x map context, so 1x frames there are "
      "simply too small.\n")

    a("## Index sanity\n")
    problems = res["index_problems"]
    if not problems:
        a("Every campaign `.rmp` line parses as one `id = value` entry.\n")
    else:
        a("Malformed campaign index entries (an assembler append without a "
          "preceding newline silently drops the first id):\n")
        for p, n, why in problems:
            a(f"- `{p}:{n}`: {why}")
        a("")

    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def write_runtime_list(path, entries):
    """Write the id list the campaign build reads at startup."""
    lines = ["# P6014: SD art loaded in HD mode - generated by "
             "tools/audit-hd-content.py\n",
             "# id<TAB>framesize<TAB>source\n"]
    for e in sorted(entries, key=lambda x: x["id"]):
        lines.append(f"{e['id']}\t{fmt(e['hd_size'])}\t{e['hd_path']}\n")
    pathlib.Path(path).write_text("".join(lines), encoding="utf-8")


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--content", default=str(DEFAULT_CONTENT),
                    help="assembled campaign content root")
    ap.add_argument("--mm", default=str(DEFAULT_MM),
                    help="MegaMod 0.8.5 content install")
    ap.add_argument("--p6014", default=str(DEFAULT_P6014),
                    help="p6014 content dir (base/, addons/)")
    ap.add_argument("--report", default=str(ROOT / "HD-AUDIT.md"),
                    help="markdown report to write")
    ap.add_argument("--runtime-list", default=None,
                    help="write the SD-in-HD id list the game reads")
    ap.add_argument("--warn-only", action="store_true",
                    help="never fail (used by the assembler)")
    ap.add_argument("--quiet", action="store_true", help="summary only")
    a = ap.parse_args()

    content = pathlib.Path(a.content).expanduser()
    mm = pathlib.Path(a.mm).expanduser()
    p6014 = pathlib.Path(a.p6014).expanduser()
    if not content.is_dir():
        sys.exit(f"error: no assembled content at {content}")

    res = audit(content, mm, p6014)

    if not a.quiet:
        write_report(pathlib.Path(a.report), res)
    if a.runtime_list:
        write_runtime_list(a.runtime_list, res["runtime"])

    total = len(res["ok"]) + len(res["sd_in_hd"]) + len(res["allowed"]) \
        + len(res["no_ref"])
    print(f"HD audit: {total} campaign art ids, "
          f"{len(res['ok']) - len(res['sd_only'])} HD, "
          f"{len(res['sd_in_hd'])} SD-in-HD, "
          f"{len(res['allowed'])} allow-listed, "
          f"{len(res['no_ref'])} without an HD counterpart")
    for e in res["sd_in_hd"]:
        print(f"  SD-in-HD {e['id']}: {fmt(e['hd_size'])} from "
              f"{e['hd_path']} ({e['why']})")
    for p, n, why in res["index_problems"]:
        print(f"  malformed index {p}:{n}: {why}")
    print(f"report: {a.report}")

    if res["index_problems"] and not a.warn_only:
        return 1
    if res["sd_in_hd"] and not a.warn_only:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())

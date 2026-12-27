#!/usr/bin/env python3
"""Assemble a Project 6014 campaign content directory.

Combines a MegaMod content install (packages + HD addon) with the
p6014 archive content: p6014-unique ships/comms/nav resources are exposed
through an extra resource index, and p6014 HD ship art is wired into the
mm-hd addon as a second extra index.

Usage:
  tools/assemble-campaign-content.py --mm ~/projects/megamod-content \
      --p6014 ~/projects/project6014/sc2/content --out /tmp/p6014-content
"""
import argparse, os, pathlib, re, shutil, subprocess, sys, zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
# p6014 assets that were deleted from the public p6014 content tree in its
# "Spring file cleaning" commits, but are still referenced by uqm.rmp / its
# conversation modules (Androsynth + the unused SlaveRace shell). Kept in the
# repo so the campaign content works without patching the p6014 checkout.
P6014_RESTORED = ROOT / "assets" / "p6014-restored"


def read_uqm_version():
    """Read the engine version from src/uqmversion.h (non-RC defines)."""
    text = (ROOT / "src" / "uqmversion.h").read_text(encoding="utf-8")
    versions = {}
    for name in ("MAJOR", "MINOR", "PATCH"):
        matches = re.findall(
                r"^\s*#\s*define\s+UQM_%s_VERSION\s+(\d+)" % name,
                text, re.M)
        if not matches:
            raise SystemExit("could not read UQM_%s_VERSION" % name)
        versions[name] = int(matches[-1])
    return (versions["MAJOR"], versions["MINOR"], versions["PATCH"])


UQM_MAJOR_VERSION, UQM_MINOR_VERSION, UQM_PATCH_VERSION = read_uqm_version()

SHIPS = ["baul", "foonfoon", "isd", "lurg", "slykohr", "transport"]
COMMS = ["androsynth", "chmmr", "human", "lurg", "transport", "shofixticolony",
         "slaverace", "syreenbase", "syreenhome", "yehatpkunk"]
# extra engine ids the 0.8.5 code still expects from p6014 content
EXTRA_IDS = [
    "graphics.hyperholes", "graphics.hypersuns", "graphics.npcbubble",
    "graphics.orzspace", "graphics.orzspaceportal",
    "graphics.segue_orzspaceportal", "colortable.quasispace",
    "colortable.orzspace", "graphics.newgame2x", "graphics.newgame4x",
    "font.fallbackto1x", "font.fallbackto2x", "font.fallbackto4x",
    "graphics.circles_a", "graphics.circles_b", "graphics.circles_c",
    "text.lefthurry", "text.gammajanus", "text.shocrashsite",
    "text.gammajanus", "credits.background2x", "credits.background4x",
    "music.mainmenu", "graphics.starbase_procyon", "graphics.starbase_gaia",
]
# p6014's 4x art for these ids is laid out for p6014's own SIS geometry,
# which the campaign does not use (MegaMod's sis.c/status.c draw the SIS).
# Loading them produces misplaced/overlapping panels, so keep MegaMod's
# coherent HD art for the SIS frame and menus until sis.c is ported.
P6014_HD_EXCLUDE = {
    # Space/IP art: p6014's "hires4x" pack is only partly 4x (planets are
    # 12px stamps), so using it on MegaMod's 4x canvas blanks the system view
    # and breaks collision geometry. Keep MegaMod's HD space art.
    "graphics.planets", "graphics.ambient", "graphics.nebulae",
    "graphics.orbitbackground", "graphics.orbitenter",
    "graphics.orbview", "graphics.truespacesun", "graphics.truespacesunblue",
    "graphics.truespacesungreen", "graphics.truespacesunorange",
    "graphics.truespacesunred", "graphics.truespacesunwhite",
    "graphics.truespacesunyellow",
    # NOT the hyperspace star/portal sets: the campaign's hyper.c (p6014) indexes
    # them with its own layout (32 frames per colour/type block). MegaMod's art
    # has a different layout, so the indices land on missing frames and the main
    # hyperspace view draws nothing (radar is separate). p6014's art is only
    # ~3.1x, but it matches the code and is visible.
    "graphics.miscdata", "graphics.stars", "graphics.segue",
}

# Art the campaign's own SIS/status/outfit code renders: p6014 must supply it,
# because MegaMod's versions are drawn for the Vindicator-era layout.
SIS_IDS = {
    "graphics.activity", "graphics.playmenu", "graphics.meleemenu",
    "graphics.modulesmenu", "graphics.outfit", "graphics.outfitmodules",
    "graphics.status", "graphics.flagshipskeleton", "graphics.blueprints",
    "graphics.shipyard", "music.outfit",
}

SHIP_INDEX = {f"ship.{s}.code": 28 + i for i, s in enumerate(SHIPS)}
# p6014 nav/galaxy art frames differ from MegaMod's; force the campaign's own
FORCE_IDS = {
    "graphics.hyperstars", "graphics.hyperstars.anim", "graphics.hyperholes",
    "graphics.hypersuns", "graphics.npcbubble", "graphics.orzspace",
    "graphics.orzspaceportal", "graphics.segue_orzspaceportal",
    "graphics.newgame",
    # SIS/explorer presentation (p6014 uses an explorer, not the Vindicator)
    "graphics.flagship", "graphics.flagshipskeleton",
    "graphics.flagshipstatus", "graphics.blueprints", "graphics.shipyard",
    "graphics.starbase", "graphics.starbase_gaia",
}
FORCE_IDS -= P6014_HD_EXCLUDE
FORCE_IDS |= SIS_IDS

# SIS panels whose 1x art matches MegaMod's SD frame geometry exactly; they are
# overridden in SD while HD uses the rescaled '-mmod' versions.
P6014_SD_IDS = {
    "graphics.flagshipstatus",
    "ship.flagship.graphics.captain",
}


def _png_dims(path):
    import struct
    b = pathlib.Path(path).read_bytes()[:33]
    return struct.unpack(">II", b[16:24])


def _scale_png(src, dst, w, h):
    import subprocess
    dst.parent.mkdir(parents=True, exist_ok=True)
    if shutil.which("sips"):
        subprocess.run(["sips", "-z", str(int(round(h))), str(int(round(w))),
                        str(src), "--out", str(dst)],
                       check=True, stdout=subprocess.DEVNULL,
                       stderr=subprocess.DEVNULL)
        return
    # Non-macOS fallback: the pure-Python Lanczos resampler below.
    sw, sh, rows = _read_png(src)
    _, _, scaled = _scale_rgba(sw, sh, rows, max(1, int(round(w))),
                               max(1, int(round(h))))
    _write_png(dst, max(1, int(round(w))), max(1, int(round(h))), scaled)


def _compose_rects(src, over, dst, rects):
    """Paste overlapping rects (x0 y0 x1 y1, inclusive) from over onto src."""
    if shutil.which("swift") and (ROOT / "tools" / "compose-rects.swift").exists():
        subprocess.run(
            ["swift", str(ROOT / "tools" / "compose-rects.swift"),
             str(src), str(over), str(dst)] + [str(n) for n in rects],
            check=True)
        return
    w, h, rows = _read_png(src)
    ow, oh, orows = _read_png(over)
    if (w, h) != (ow, oh):
        raise SystemExit("size mismatch")
    for i in range(0, len(rects), 4):
        x0, y0, x1, y1 = rects[i:i + 4]
        for y in range(max(0, y0), min(h - 1, y1) + 1):
            for x in range(max(0, x0), min(w - 1, x1) + 1):
                o = x * 4
                rows[y][o:o + 4] = orows[y][o:o + 4]
    _write_png(dst, w, h, rows)


def _read_png(src):
    """Decode an 8-bit PNG into (width, height, [RGBA row bytearrays])."""
    import struct, zlib
    data = pathlib.Path(src).read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    i, idat, plte, trns = 8, b"", b"", b""
    sw = sh = None
    while i < len(data):
        ln = struct.unpack(">I", data[i:i+4])[0]
        typ = data[i+4:i+8]
        blk = data[i+8:i+8+ln]
        if typ == b"IHDR":
            sw, sh, bd, ct, _, _, inter = struct.unpack(">IIBBBBB", blk)
            assert bd == 8 and inter == 0 and ct in (2, 3, 6), (bd, ct, inter)
        elif typ == b"IDAT":
            idat += blk
        elif typ == b"PLTE":
            plte = blk
        elif typ == b"tRNS":
            trns = blk
        elif typ == b"IEND":
            break
        i += 12 + ln
    ch = {2: 3, 3: 1, 6: 4}[ct]
    stride = sw * ch
    raw = zlib.decompress(idat)
    prev = bytearray(stride)
    rows = []
    pos = 0
    for y in range(sh):
        f = raw[pos]; pos += 1
        line = bytearray(raw[pos:pos+stride]); pos += stride
        if f == 1:
            for x in range(ch, stride):
                line[x] = (line[x] + line[x-ch]) & 0xff
        elif f == 2:
            for x in range(stride):
                line[x] = (line[x] + prev[x]) & 0xff
        elif f == 3:
            for x in range(stride):
                a = line[x-ch] if x >= ch else 0
                line[x] = (line[x] + ((a + prev[x]) >> 1)) & 0xff
        elif f == 4:
            for x in range(stride):
                a = line[x-ch] if x >= ch else 0
                b = prev[x]
                c = prev[x-ch] if x >= ch else 0
                p = a + b - c
                pa, pb, pc = abs(p-a), abs(p-b), abs(p-c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[x] = (line[x] + pr) & 0xff
        rows.append(line)
        prev = line
    if ch == 1:
        # Palette: one RGBA colour per index, opaque unless tRNS says so.
        colours = [plte[n:n+3] + (trns[n // 3:n // 3 + 1] or b"\xff")
                   for n in range(0, len(plte), 3)]
        rows = [bytearray(b"".join(colours[c] for c in r)) for r in rows]
    if ch == 3:
        rows = [bytearray(b"".join(bytes(r[x*3:x*3+3]) + b"\xff"
                                    for x in range(sw))) for r in rows]
    return sw, sh, rows


def _write_png(dst, w, h, rows):
    """Write RGBA rows as an 8-bit RGBA PNG (filter 0, one deflate stream)."""
    import struct, zlib

    def chunk(typ, payload):
        return (struct.pack(">I", len(payload)) + typ + payload
                + struct.pack(">I", zlib.crc32(typ + payload) & 0xffffffff))

    out = bytearray()
    for y in range(h):
        out.append(0)
        out += rows[y][:w*4]
    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(bytes(out), 9))
           + chunk(b"IEND", b""))
    dst = pathlib.Path(dst)
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(png)


def _crop_png_top(src, dst, w, h):
    """Crop the top ``w`` x ``h`` pixels out of an RGBA PNG.

    p6014's Explorer SIS panel is 190x548 but only its top 411 rows carry the
    panel's content (p6014 lays the SIS out at 3x vertically); the rest is
    filler. Cropping the content off and scaling it up to MegaMod's 548-tall
    frame puts the labels back on the panel's black areas.
    """
    sw, sh, rows = _read_png(src)
    assert w <= sw and h <= sh
    _write_png(dst, w, h, rows)


# p6014's SIS panel paints its background (black + blue grid) with a red
# channel of exactly 0; every pixel of the ship baked into the art has red.
def _is_grid_blue(c):
    return c[0] == 0 and c[2] >= 16


def _erase_baked_ship(png, box):
    """Delete the ship p6014 painted into the SIS panel and rebuild the
    background it covered.

    p6014's Explorer panel art is a nearest-neighbour upscale, so the Explorer
    baked into it is chunky. The panel's own background is black plus a blue
    grid, all of which has r == 0, so inside ``box`` the ship is exactly the
    pixels with red in them. Behind those pixels is black, except where one of
    the panel's vertical grid lines ran under the ship: those are refilled by
    interpolating the line from the pixels just above and just below the
    covered run. A line only comes back if the art still has it on both sides
    of the ship - the panel's baked-in black box has already cut the inner
    grid lines short there, and that has to stay as it is.

    The row/column numbers below (the clean band rows used to spot vertical
    grid lines, and the outside columns the horizontal grid stubs are read
    from) are measured on p6014's panel once it is cropped to 190x411.
    """
    w, h, rows = _read_png(png)

    def get(x, y):
        o = x * 4
        r = rows[y]
        return (r[o], r[o+1], r[o+2], r[o+3])

    def put(x, y, c):
        o = x * 4
        rows[y][o:o+4] = bytes(c)

    x0, y0, x1, y1 = box
    cols = {x: [y for y in range(y0, y1 + 1) if get(x, y)[0] > 0]
            for x in range(x0, x1 + 1)}
    # columns carrying a vertical grid line, measured on the clean band rows
    # well above the ship
    line_cols = {x for x in range(x0, x1 + 1)
                 if all(_is_grid_blue(get(x, y)) for y in range(92, 146))}
    fill = {}
    for x, ys in cols.items():
        i = 0
        while i < len(ys):
            j = i
            while j + 1 < len(ys) and ys[j+1] == ys[j] + 1:
                j += 1
            ya, yb = ys[i], ys[j]
            above, below = get(x, ya - 1), get(x, yb + 1)
            # the outer grid lines are the only ones left standing next to the
            # ship; a horizontal grid line ends in a short stub against them,
            # and the ship's crystals cover that stub, so read the stub colour
            # off the same row a few pixels further out
            refx = 5 if x <= 11 else (184 if x >= 179 else None)
            for y in range(ya, yb + 1):
                ref = get(refx, y) if refx is not None else None
                if ref is not None and _is_grid_blue(ref):
                    fill[(x, y)] = ref
                elif _is_grid_blue(above) and _is_grid_blue(below):
                    t = (y - ya + 1) / (yb - ya + 2.0)
                    fill[(x, y)] = tuple(
                        int(round(above[c] * (1 - t) + below[c] * t))
                        for c in range(3)) + (255,)
                elif x in line_cols and _is_grid_blue(above):
                    fill[(x, y)] = above
                elif x in line_cols and _is_grid_blue(below):
                    fill[(x, y)] = below
                else:
                    fill[(x, y)] = (0, 0, 0, 255)
            i = j + 1
    for (x, y), c in fill.items():
        put(x, y, c)
    _write_png(png, w, h, rows)


def _sprite_content_box(rows, w, h):
    """Bounding box of the non-transparent pixels of an RGBA sprite."""
    x0, y0, x1, y1 = w, h, -1, -1
    for y in range(h):
        r = rows[y]
        for x in range(w):
            if r[x*4+3]:
                x0, x1 = min(x0, x), max(x1, x)
                y0, y1 = min(y0, y), max(y1, y)
    return x0, y0, x1, y1


def _lanczos(x, a=3.0):
    import math
    if x == 0:
        return 1.0
    if abs(x) >= a:
        return 0.0
    px = math.pi * x
    return (a * math.sin(px) * math.sin(px / a)) / (px * px)


def _resample_taps(nsrc, ndst, a=3.0):
    """Lanczos tap list (source index, weight) for every destination pixel."""
    import math
    scale = ndst / nsrc
    fs = 1.0 / scale if scale < 1 else 1.0
    sup = a * fs
    taps = []
    for i in range(ndst):
        c = (i + 0.5) / scale - 0.5
        ws = [(j, _lanczos((j - c) / fs, a))
              for j in range(int(math.floor(c - sup)) + 1,
                             int(math.ceil(c + sup)))]
        ws = [(min(max(j, 0), nsrc - 1), v) for j, v in ws if v]
        total = sum(v for _, v in ws)
        taps.append([(j, v / total) for j, v in ws])
    return taps


def _scale_rgba(w, h, rows, nw, nh):
    """Separable Lanczos-3 resample of RGBA rows (alpha-premultiplied)."""
    prem = []
    for y in range(h):
        r = rows[y]
        prem.append([(r[x*4] * r[x*4+3] / 255.0,
                      r[x*4+1] * r[x*4+3] / 255.0,
                      r[x*4+2] * r[x*4+3] / 255.0,
                      float(r[x*4+3])) for x in range(w)])
    tx = _resample_taps(w, nw)
    tmp = []
    for y in range(h):
        src, line = prem[y], []
        for taps in tx:
            r = g = b = a = 0.0
            for j, v in taps:
                p = src[j]
                r += p[0] * v; g += p[1] * v; b += p[2] * v; a += p[3] * v
            line.append((r, g, b, a))
        tmp.append(line)
    ty = _resample_taps(h, nh)
    out = []
    for taps in ty:
        line = bytearray()
        for x in range(nw):
            r = g = b = a = 0.0
            for j, v in taps:
                p = tmp[j][x]
                r += p[0] * v; g += p[1] * v; b += p[2] * v; a += p[3] * v
            a = max(0.0, min(255.0, a))
            if a < 0.5:
                line += b"\x00\x00\x00\x00"
                continue
            f = 255.0 / a
            line += bytes((max(0, min(255, int(round(r * f)))),
                           max(0, min(255, int(round(g * f)))),
                           max(0, min(255, int(round(b * f)))),
                           int(round(a))))
        out.append(line)
    return nw, nh, out


def _paste_sprite(panel_png, sprite_png, dst_box):
    """Alpha-blend a sprite's content box into a panel at ``dst_box``.

    The sprite is resampled to the box with Lanczos so HD art is not turned
    back into hard steps on the way in.
    """
    sw, sh, srows = _read_png(sprite_png)
    bx0, by0, bx1, by1 = _sprite_content_box(srows, sw, sh)
    cut = [bytearray(srows[y][bx0*4:(bx1+1)*4]) for y in range(by0, by1+1)]
    dw = dst_box[2] - dst_box[0] + 1
    dh = dst_box[3] - dst_box[1] + 1
    _, _, srows = _scale_rgba(bx1 - bx0 + 1, by1 - by0 + 1, cut, dw, dh)
    w, h, rows = _read_png(panel_png)
    for y in range(dh):
        for x in range(dw):
            so = x * 4
            s = srows[y]
            a = s[so+3]
            if not a:
                continue
            o = (dst_box[0] + x) * 4
            d = rows[dst_box[1] + y]
            f = a / 255.0
            if f >= 1.0:
                d[o:o+4] = bytes((s[so], s[so+1], s[so+2], 255))
                continue
            for c in range(3):
                d[o+c] = int(round(s[so+c] * f + d[o+c] * (1 - f)))
            d[o+3] = 255
    _write_png(panel_png, w, h, rows)

def _sample_bilinear(w, h, rows, u, v):
    """Sample an RGBA image at (u, v) in pixel-centre coordinates (y down).

    Returns (sum(r*a*w), sum(g*a*w), sum(b*a*w), sum(a*w)): premultiplied by
    alpha, so the caller unpremultiplies with the alpha it gets back. Sampling
    is done in premultiplied space so transparent pixels cannot bleed a dark
    edge into the ship.
    """
    import math
    x0 = int(math.floor(u - 0.5))
    y0 = int(math.floor(v - 0.5))
    fx = u - 0.5 - x0
    fy = v - 0.5 - y0
    acc4 = [0.0, 0.0, 0.0, 0.0]
    for dy in (0, 1):
        yy = y0 + dy
        if yy < 0 or yy >= h:
            continue
        wy = (1 - fy) if dy == 0 else fy
        row = rows[yy]
        for dx in (0, 1):
            xx = x0 + dx
            if xx < 0 or xx >= w:
                continue
            wt = ((1 - fx) if dx == 0 else fx) * wy
            if not wt:
                continue
            o = xx * 4
            a = row[o + 3]
            acc4[0] += row[o] * a * wt
            acc4[1] += row[o + 1] * a * wt
            acc4[2] += row[o + 2] * a * wt
            acc4[3] += a * wt
    return tuple(acc4)


# --- provenance of generated (-mmod) art -----------------------------------
# The assembler derives some HD art from p6014 source art. Which source matters
# to the content gate: rebuilding from 4x/HD art keeps detail, enlarging 1x art
# only makes it softer at the right frame size. Record "generated file name ->
# p6014 source path" and write it next to the pack (mmod-sources.txt), where
# tools/audit-hd-content.py reads it.
MMOD_SOURCES = {}
MMOD_SOURCE_ROOT = None


def record_mmod_source(outname, srcpath):
    """Note which p6014 art file a generated (-mmod) animation came from."""
    if MMOD_SOURCE_ROOT is None:
        return
    try:
        rel = pathlib.Path(srcpath).resolve().relative_to(
            pathlib.Path(MMOD_SOURCE_ROOT).resolve())
    except (OSError, ValueError):
        return
    MMOD_SOURCES[outname] = rel.as_posix()


def mmod_rotate_sprite(sprite, outdir, outname, mm_w, mm_h, angle_deg,
                       fit=0.98, ss=4):
    """Render one heading of a single-orientation HD sprite into a frame.

    The sprite (drawn nose up) is turned by ``angle_deg`` degrees clockwise
    about the centre of its opaque content, then shrunk into an ``mm_w`` x
    ``mm_h`` frame. One scale is used for every heading - it is derived from
    the sprite's largest radius so no heading is clipped - otherwise the ship
    would pulse as it turned.

    Rendering is 4x supersampled (``ss``): the sprite is first Lanczos-shrunk
    to its size in the 4x frame, sampled with bilinear interpolation through
    the rotation (a shrink would alias, a magnify cannot), and the 4x frame is
    then Lanczos-downscaled to the real frame. No nearest-neighbour steps.
    """
    import math
    w, h, rows = _read_png(sprite)
    bx0, by0, bx1, by1 = _sprite_content_box(rows, w, h)
    cut = [rows[y][bx0 * 4:(bx1 + 1) * 4] for y in range(by0, by1 + 1)]
    cw, ch = bx1 - bx0 + 1, by1 - by0 + 1
    pcx, pcy = cw / 2.0, ch / 2.0
    rmax = 0.0
    for y in range(ch):
        r = cut[y]
        for x in range(cw):
            if r[x * 4 + 3] > 8:
                rmax = max(rmax, math.hypot(x + 0.5 - pcx, y + 0.5 - pcy))
    assert rmax > 0, "%s has no opaque pixels" % (sprite,)
    scale = min(mm_w, mm_h) * fit / (2.0 * rmax)
    # pre-shrink with Lanczos: the bilinear gather below then only magnifies
    pw = max(1, int(round(cw * scale * ss)))
    ph = max(1, int(round(ch * scale * ss)))
    _, _, pre = _scale_rgba(cw, ch, cut, pw, ph)
    upcx, upcy = pcx * pw / cw, pcy * ph / ch
    th = math.radians(angle_deg)
    ct, st = math.cos(th), math.sin(th)
    W, H = mm_w * ss, mm_h * ss
    big = []
    for Y in range(H):
        vy = (Y + 0.5) / ss - mm_h / 2.0
        line = bytearray(W * 4)
        for X in range(W):
            vx = (X + 0.5) / ss - mm_w / 2.0
            # inverse of the rotation, in the pre-shrunk sprite's pixels
            u = upcx + (vx * ct + vy * st) / scale * pw / cw
            v = upcy + (-vx * st + vy * ct) / scale * ph / ch
            pr, pg, pb, pa = _sample_bilinear(pw, ph, pre, u, v)
            if pa < 0.5:
                continue
            o = X * 4
            line[o] = max(0, min(255, int(round(pr / pa))))
            line[o + 1] = max(0, min(255, int(round(pg / pa))))
            line[o + 2] = max(0, min(255, int(round(pb / pa))))
            line[o + 3] = max(0, min(255, int(round(pa))))
        big.append(line)
    _, _, out = _scale_rgba(W, H, big, mm_w, mm_h)
    _write_png(pathlib.Path(outdir) / outname, mm_w, mm_h, out)


def mmod_explorer_nav(srcani, sprite, mmzipname, mm_member, outdir, outname,
                      mm_w, mm_h):
    """Build MegaMod's in-system flagship rotation set from the HD Explorer.

    p6014's nav art (``addons/hires4x/nav/explorer_ip.ani``) is a 16-step
    rigid rotation of one 33x36 image - frame k points 22.5k degrees clockwise
    from "up", and its specular highlight turns with the hull, so the light
    direction is baked into the ship rather than into the screen (measured on
    all 16 frames). Enlarging those 1x frames is what made the stamp soft.
    p6014's only real HD Explorer art is a single nose-up sprite
    (``ships/explorer/explorer-big-000.png``), so re-derive the same 16
    headings from it at MegaMod's frame size: the rotation then keeps p6014's
    own lighting behaviour while carrying actual detail.
    """
    import zipfile
    with zipfile.ZipFile(mmzipname) as z:
        mm_lines = [ln.split() for ln in
                    z.read(mm_member).decode("utf-8", "ignore").splitlines()
                    if ln.strip()]
    n = len([ln for ln in pathlib.Path(srcani).read_text().splitlines()
             if ln.strip()])
    assert n > 0, "%s is empty" % (srcani,)
    record_mmod_source(outname, sprite)
    outdir = pathlib.Path(outdir)
    stem = pathlib.Path(outname).stem
    out_lines = []
    for i in range(n):
        newname = f"{stem}-{i:03d}.png"
        mmod_rotate_sprite(sprite, outdir, newname, mm_w, mm_h,
                           360.0 * i / n)
        mm_fields = mm_lines[min(i, len(mm_lines) - 1)]
        out_lines.append(f"{newname} {' '.join(mm_fields[1:])}\n")
    (outdir / outname).write_text("".join(out_lines))
    return outname


def mmod_scale_ani(srcdir, srcani, mmzipname, mm_member, outdir, outname,
                   mm_w, mm_h, uniform=False, crop_top=None, ship_sprite=None,
                   fit=False):
    """Resize a p6014 HD animation to MegaMod's frame geometry.

    MegaMod's SIS layout expects its own art dimensions/hotspots; p6014's HD
    art is drawn at a different scale. Scale every frame to MegaMod's frame 0
    size (preserving aspect via the given target w/h) and reuse MegaMod's
    hotspot columns, writing '<name>-mmod.ani' + '-mmod' frame images.

    ``ship_sprite`` = (sprite_png, erase_box, dst_box) replaces the ship
    painted into frame 0's art (p6014's SIS panel has a chunky upscaled
    Explorer baked in) with the HD sprite at ``sprite_png``: ``erase_box``
    bounds the bad pixels in frame 0's (cropped) pixel space and the sprite is
    alpha-blended into ``dst_box`` of the scaled frame, so it is resampled
    only once.
    """
    import zipfile
    record_mmod_source(outname, pathlib.Path(srcdir) / srcani)
    with zipfile.ZipFile(mmzipname) as z:
        mm_lines = [ln.split() for ln in
                    z.read(mm_member).decode("utf-8", "ignore").splitlines()
                    if ln.strip()]
    src_lines = [ln.split() for ln in
                 (pathlib.Path(srcdir) / srcani).read_text().splitlines()
                 if ln.strip()]
    outdir = pathlib.Path(outdir)
    first_w, first_h = _png_dims(pathlib.Path(srcdir) / src_lines[0][0])
    if crop_top:
        first_h = crop_top
    out_lines = []
    for i, fields in enumerate(src_lines):
        img = pathlib.Path(srcdir) / fields[0]
        if not img.exists():
            continue
        w, h = _png_dims(img)
        sprite_at = None
        if crop_top and i == 0:
            cropped = pathlib.Path(outdir) / "flagshipstatus-crop.png"
            _crop_png_top(img, cropped, w, min(crop_top, h))
            if ship_sprite:
                _erase_baked_ship(cropped, ship_sprite[1])
                sprite_at = ship_sprite
            img = cropped
            w, h = w, crop_top
        if uniform:
            # every frame goes to the target size; used when the frames have
            # different pixel sizes but the same aspect (outfit rows/portrait)
            nw, nh = mm_w, mm_h
        else:
            nw = w * mm_w / first_w
            nh = h * mm_h / first_h
        stem = pathlib.Path(outname).stem
        newname = f"{stem}-{i:03d}.png"
        if fit:
            # Scale preserving aspect into the target box, centre it, and
            # resample with Lanczos. p6014's in-system Explorer art is only
            # 33x36; stretching that to MegaMod's 52x52 frame both distorted
            # the ship and turned it into hard steps.
            scale = min(mm_w / w, mm_h / h)
            nw = max(1, int(round(w * scale)))
            nh = max(1, int(round(h * scale)))
            sw, sh, rows = _read_png(img)
            _, _, scaled = _scale_rgba(sw, sh, rows, nw, nh)
            canvas = [bytearray(mm_w * 4) for _ in range(mm_h)]
            ox = (mm_w - nw) // 2
            oy = (mm_h - nh) // 2
            for y in range(nh):
                canvas[oy + y][ox * 4:(ox + nw) * 4] = scaled[y]
            _write_png(outdir / newname, mm_w, mm_h, canvas)
        else:
            _scale_png(img, outdir / newname, nw, nh)
        if sprite_at:
            # same box, in the scaled frame's pixels
            kx, ky = int(round(nw)) / w, int(round(nh)) / h
            box = sprite_at[2]
            _paste_sprite(outdir / newname, sprite_at[0],
                          (round(box[0] * kx), round(box[1] * ky),
                           round((box[2] + 1) * kx) - 1,
                           round((box[3] + 1) * ky) - 1))
        mm_fields = mm_lines[min(i, len(mm_lines) - 1)]
        out_lines.append(f"{newname} {' '.join(mm_fields[1:])}\n")
    (outdir / outname).write_text("".join(out_lines))
    return outname

def _scale_png_indexed(src, dst, nw, nh):
    """Nearest-neighbour resize of an 8-bit palette PNG, palette kept.

    The hangar's power lines are animated by cycling the colour map, so their
    frame must stay a palette image; an RGBA copy would show the raw (pink)
    palette and never move.
    """
    import struct, zlib
    data = pathlib.Path(src).read_bytes()
    i, idat, keep = 8, b"", []
    while i < len(data):
        ln = struct.unpack(">I", data[i:i+4])[0]
        typ, blk = data[i+4:i+8], data[i+8:i+8+ln]
        if typ == b"IHDR":
            w, h, bd, ct, _, _, inter = struct.unpack(">IIBBBBB", blk)
            assert (bd, ct, inter) == (8, 3, 0), (bd, ct, inter)
        elif typ == b"IDAT":
            idat += blk
        elif typ in (b"PLTE", b"tRNS"):
            keep.append((typ, blk))
        i += 12 + ln
    raw, prev, rows, pos = zlib.decompress(idat), bytearray(w), [], 0
    for _ in range(h):
        f, line = raw[pos], bytearray(raw[pos+1:pos+1+w])
        pos += 1 + w
        for x in range(w):
            a = line[x-1] if x else 0
            b = prev[x]
            c = prev[x-1] if x else 0
            if f == 1:
                p = a
            elif f == 2:
                p = b
            elif f == 3:
                p = (a + b) >> 1
            elif f == 4:
                e = a + b - c
                pa, pb, pc = abs(e - a), abs(e - b), abs(e - c)
                p = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
            else:
                p = 0
            line[x] = (line[x] + p) & 0xff
        rows.append(line)
        prev = line

    def chunk(typ, payload):
        return (struct.pack(">I", len(payload)) + typ + payload
                + struct.pack(">I", zlib.crc32(typ + payload) & 0xffffffff))

    out = bytearray()
    for y in range(nh):
        src_row = rows[min(h - 1, int((y + 0.5) * h / nh))]
        out.append(0)
        out += bytes(src_row[min(w - 1, int((x + 0.5) * w / nw))]
                     for x in range(nw))
    pathlib.Path(dst).write_bytes(
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", nw, nh, 8, 3, 0, 0, 0))
        + b"".join(chunk(t, b) for t, b in keep)
        + chunk(b"IDAT", zlib.compress(bytes(out), 9))
        + chunk(b"IEND", b""))


# p6014's HD screens are drawn for a 1074-pixel-wide SIS window, MegaMod's is
# 972. campaign6014/compat.h converts positions with the same ratio
# (P6014_HD_POS), so art and code line up.
P6014_HD_RATIO = 972 / 1074


def mmod_use_hd_frames(srcdir, srcani, outdir, outname, frames):
    """Replace some frames of a generated '-mmod' animation by p6014's real
    HD drawing, scaled as one block (size and hotspot) to MegaMod's window."""
    srcdir, outdir = pathlib.Path(srcdir), pathlib.Path(outdir)
    src = [ln.split() for ln in (srcdir / srcani).read_text().splitlines()
           if ln.strip()]
    ani = outdir / outname
    lines = ani.read_text().splitlines()
    for n in frames:
        name, transparent, cmap, hx, hy = src[n][:5]
        w, h = _png_dims(srcdir / name)
        nw, nh = round(w * P6014_HD_RATIO), round(h * P6014_HD_RATIO)
        target = lines[n].split()[0]
        if (srcdir / name).read_bytes()[25] == 3:
            _scale_png_indexed(srcdir / name, outdir / target, nw, nh)
        else:
            _scale_png(srcdir / name, outdir / target, nw, nh)
        lines[n] = (f"{target} {transparent} {cmap} "
                    f"{round(int(hx) * P6014_HD_RATIO)} "
                    f"{round(int(hy) * P6014_HD_RATIO)}")
    ani.write_text("\n".join(lines) + "\n")


def p6014_source(p6, rel):
    """Resolve a p6014 content-relative path, allowing repo-restored files."""
    candidate = p6 / rel
    if candidate.exists():
        return candidate
    restored = P6014_RESTORED / rel
    if restored.exists():
        return restored
    return candidate


def _materialize_dir(path):
    """Turn a symlink to a directory into a real dir of symlinks."""
    if path.is_symlink():
        target = path.resolve()
        path.unlink()
        path.mkdir(parents=True)
        for child in target.iterdir():
            os.symlink(child.resolve(), path / child.name)
    elif not path.exists():
        path.mkdir(parents=True)


def merge_restored_tree(src, dst):
    """Overlay repo-restored files into an assembled addon directory."""
    if not src.is_dir():
        return
    for child in src.iterdir():
        if child.suffix == ".rmp":
            continue
        target = dst / child.name
        if child.is_dir():
            _materialize_dir(target)
            merge_restored_tree(child, target)
        elif not target.exists() and not target.is_symlink():
            target.parent.mkdir(parents=True, exist_ok=True)
            os.symlink(child.resolve(), target)


def merge_restored_rmp(rmp_path, restored_rmp, old_prefix, new_prefix):
    """Append restored rmp entries (with addon path rewritten)."""
    if not restored_rmp.exists():
        return
    data = rmp_path.read_text(encoding="utf-8", errors="ignore")
    if data and not data.endswith("\n"):
        rmp_path.write_text(data + "\n", encoding="utf-8")
    extra = parse_rmp(restored_rmp)
    with rmp_path.open("a", encoding="utf-8") as fp:
        for k, v in sorted(extra.items()):
            fp.write(f"{k} = {v.replace(old_prefix, new_prefix)}\n")


def parse_rmp(path):
    d = {}
    for line in open(path, encoding="utf-8", errors="ignore"):
        line = line.strip()
        if "=" in line and not line.startswith("#"):
            k, v = line.split("=", 1)
            d[k.strip()] = v.strip()
    return d


def append_rmp(path, text):
    """Append index entries, guaranteeing they start on a new line.

    p6014's .rmp files do not always end with a newline. Appending straight on
    glues the first new entry onto the last existing line, and the resource
    system then reads the whole thing as one value -- the id is lost silently
    (this ate graphics.status in the HD pack). tools/audit-hd-content.py also
    reports any index line that parses as two entries.
    """
    path = pathlib.Path(path)
    data = path.read_text(encoding="utf-8", errors="ignore")
    with path.open("a", encoding="utf-8") as fp:
        if data and not data.endswith("\n"):
            fp.write("\n")
        fp.write(text)



def parse_string_entries(text):
    """Return [(name, value, value_line_index)] for each gamestring entry."""
    lines = text.splitlines()
    entries = []
    i = 0
    while i < len(lines):
        if lines[i].startswith("#("):
            name = lines[i][2:].rstrip(")").strip()
            j = i + 1
            while j < len(lines) and (not lines[j].strip()
                    or lines[j].lstrip().startswith("#")):
                j += 1
            if j < len(lines):
                entries.append((name, lines[j], j))
            i = j + 1
        else:
            i += 1
    return entries


def merge_star_names(mm_text, p6_text, count=132):
    """Merge p6014's gamestrings into MegaMod's positional table.

    MegaMod's file stays authoritative and keeps its indices (all MegaMod
    code, and most campaign code, addresses strings by numeric offset). Two
    additions:
    - the star-name block is replaced with p6014's names (same ordering);
    - any p6014 entry whose name does not exist in MegaMod's file is
      appended at the end, so p6014-only strings (campaign text, hires-pack
      messages) are available without shifting MegaMod's indices.
    """
    mm_entries = parse_string_entries(mm_text)
    p6_entries = parse_string_entries(p6_text)
    lines = mm_text.splitlines()
    for (_, _, line_no), (_, value, _) in zip(mm_entries[:count],
                                             p6_entries[:count]):
        lines[line_no] = value

    # SIS-facing names come from p6014: its flagship is the Explorer, and its
    # default ship name is "Discovery" (MegaMod's table says "Vindicator").
    p6_by_name = {name: value for name, value, _ in p6_entries}
    for name, _, line_no in mm_entries:
        if name in ("Vindicator", "FLAGSHIP", "Zelnick") \
                and name in p6_by_name:
            lines[line_no] = p6_by_name[name]

    mm_names = {name for name, _, _ in mm_entries}
    extra = [(name, value) for name, value, _ in p6_entries
             if name not in mm_names and value.strip()]
    if extra:
        lines.append("")
        lines.append("#( ---- Project 6014 strings (appended) ---- )")
        for name, value in extra:
            lines.append(f"#({name})")
            lines.append(value)
            lines.append("")
    return "\n".join(lines) + "\n"


def _repair_ani_refs(ani_path):
    """Point an .ani at the zero-padded frame names when its own are typos.

    p6014's ``base/lander/bio/lifehh.ani`` says ``lifehh-01.png`` where the
    frames are ``lifehh-001.png``, so the id was dropped and creature type 30
    had no art at all in SD.  Only rewrites a reference when the named file is
    missing *and* a zero-padded sibling exists; returns True if it rewrote the
    file (in which case it is a real file, not the symlink).
    """
    ani_path = pathlib.Path(ani_path)
    try:
        lines = ani_path.read_text().splitlines()
    except OSError:
        return False
    changed = False
    fixed = []
    for line in lines:
        fields = line.split()
        if fields:
            name = fields[0]
            target = ani_path.parent / name
            if not target.exists():
                stem, dot, ext = name.rpartition(".")
                head, dash, num = stem.rpartition("-")
                if dash and num.isdigit():
                    padded = f"{head}-{int(num):03d}.{ext}"
                    if (ani_path.parent / padded).exists():
                        fields[0] = padded
                        line = " ".join(fields)
                        changed = True
        fixed.append(line)
    if changed:
        ani_path.unlink()
        ani_path.write_text("\n".join(fixed) + "\n")
    return changed

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mm", required=True, help="MegaMod content dir (packages/, addons/)")
    ap.add_argument("--p6014", required=True, help="p6014 content dir (base/, addons/)")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()

    mm = pathlib.Path(a.mm).expanduser()
    p6 = pathlib.Path(a.p6014).expanduser()
    out = pathlib.Path(a.out).expanduser()
    global MMOD_SOURCE_ROOT
    MMOD_SOURCE_ROOT = p6
    if out.exists():
        shutil.rmtree(out)
    (out / "packages").mkdir(parents=True)
    (out / "addons").mkdir()

    # MegaMod base package + HD addon (HD zip lives at addons/ root by design)
    base = next(mm.glob("packages/mm-*-content.uqm"))
    os.symlink(base.resolve(), out / "packages" / base.name)
    # The engine's content package name follows the source version (0.8.6);
    # point that name at the installed package when no matching file exists.
    expected_base = "mm-%d.%d.%d-content.uqm" % (
            UQM_MAJOR_VERSION, UQM_MINOR_VERSION, UQM_PATCH_VERSION)
    if expected_base != base.name:
        os.symlink(base.resolve(), out / "packages" / expected_base)
    hd = next(mm.glob("addons/mm-*-hd-content.uqm"))
    os.symlink(hd.resolve(), out / "addons" / hd.name)
    expected_hd = "mm-%d.%d.%d-hd-content.uqm" % (
            UQM_MAJOR_VERSION, UQM_MINOR_VERSION, UQM_PATCH_VERSION)
    if expected_hd != hd.name:
        os.symlink(hd.resolve(), out / "addons" / expected_hd)
    shutil.copy(mm / "version", out / "version")

    # Screenshot hotkey: expose F2 in the menu key map (menu.key is loaded
    # from the content root with the implicit "menu." prefix).
    with zipfile.ZipFile(base) as z:
        menu_keys = z.read("menu.key").decode("utf-8", "ignore")
    menu_keys = re.sub(r"(?m)^screenshot\.\d+ = .*$",
            "screenshot.1 = STRING:key F2", menu_keys)
    if "screenshot.1" not in menu_keys:
        menu_keys = menu_keys.rstrip() + "\nscreenshot.1 = STRING:key F2\n"
    (out / "menu.key").write_text(menu_keys, encoding="utf-8")

    # Star names: p6014 reorders/renames the whole star list, so take its
    # names for the star-name block (first 132 entries) while keeping
    # MegaMod's string layout; later entries are unrelated UI/module strings.
    with zipfile.ZipFile(base) as z:
        mm_strings = z.read("base/gamestrings.txt").decode("utf-8")
    p6_strings = (p6 / "base" / "gamestrings.txt").read_text(encoding="utf-8")
    merged = merge_star_names(mm_strings, p6_strings)
    (out / "base").mkdir(exist_ok=True)
    (out / "base" / "gamestrings.txt").write_text(merged, encoding="utf-8")
    # Project 6014 code indexes its own table; ship it separately so campaign
    # sources can use p6014's indices while MegaMod code keeps the merged one.
    (out / "base" / "p6014-gamestrings.txt").write_text(
        p6_strings, encoding="utf-8")

    mm_rmp = {}
    with zipfile.ZipFile(base) as z:
        mm_rmp = parse_rmp_text(z.read("uqm.rmp").decode("utf-8", "ignore"))
        mm_files = set(z.namelist())
        mm_dirs = {n.rstrip("/") for n in mm_files}

    p6_rmp = parse_rmp(p6 / "uqm.rmp")
    base_extra = P6014_RESTORED / "base-extra.rmp"
    if base_extra.exists():
        for k, v in parse_rmp(base_extra).items():
            p6_rmp.setdefault(k, v)

    # MegaMod's SIS/status code draws the player ship from
    # ship.flagship.graphics.flagship.*; point those at p6014's explorer art so
    # the explorer shows up without swapping the MegaMod UI architecture.
    p6_rmp = dict(p6_rmp)
    for size in ("big", "med", "sml"):
        p6_rmp[f"ship.flagship.graphics.flagship.{'large' if size=='big' else 'medium' if size=='med' else 'small'}"] = \
            f"GFXRES:base/ships/explorer/Explorer-{size}.ani"
    # The in-system nav icon comes from ship.flagship.icons; point it at the
    # Explorer too (p6014 keeps the Vindicator art there).
    p6_rmp["ship.flagship.icons"] = "GFXRES:base/ships/explorer/Explorer-icons.ani"
    # p6014 numbers its ship codes differently (SHIP:30 = its flagship); in
    # MegaMod's table the flagship is SHIP:26. Keeping p6014's value made the
    # player fight in the wrong hull (Lurg/ISD art).
    p6_rmp["ship.flagship.code"] = "SHIP:26"
    # p6014's SHIP:<n> indices are its own; MegaMod's table has a different
    # order (samatra 25, flagship 26, probe 27, plus our four added hulls).
    # Translate each ship's code by name instead of carrying p6014's index.
    for key, value in list(p6_rmp.items()):
        if not (key.startswith("ship.") and key.endswith(".code")):
            continue
        if key in mm_rmp:
            p6_rmp[key] = mm_rmp[key]
        elif key == "ship.flagship.code":
            continue
        # p6014-only ship: keep the index our SHIP_INDEX mapping produced
        name = key.split(".")[1]
        if f"ship.{name}.code" in SHIP_INDEX:
            p6_rmp[key] = f"SHIP:{SHIP_INDEX['ship.' + name + '.code']}"

    # Ids referenced by ported p6014 modules that neither index defines.
    # Point them at the closest MegaMod equivalent so the module can load.
    ID_ALIASES = {
        "comm.starbase.music": "comm.commander.music",
        "comm.commander.lowpower.music": "comm.commander.music",
        "comm.utwig.ultron.music": "comm.utwig.music",
        "comm.yehat.rebel.music": "comm.yehat.music",
        "comm.fwiffo.music": "comm.spathi.music",
    }
    for missing, existing in ID_ALIASES.items():
        if missing not in p6_rmp and existing in (mm_rmp or {}):
            p6_rmp[missing] = mm_rmp[existing]

    # --- base overlay ---
    def needed(key):
        if key in P6014_SD_IDS:
            return True
        if key in P6014_HD_EXCLUDE:
            # MegaMod's sis.c/status.c own the SIS geometry; never override
            # the art those panels are drawn from.
            return False
        if key in FORCE_IDS:
            return True
        # p6014's flagship/SIS ship art differs from MegaMod's Vindicator
        if key.startswith(("ship.flagship.", "ship.explorer.")):
            return True
        if key in mm_rmp:
            # MegaMod redefines this id; only keep p6014's value as a
            # last-loaded override when it actually differs.
            return key in p6_rmp and mm_rmp[key] != p6_rmp[key]
        # p6014-only id: MegaMod cannot supply it, so keep p6014's definition
        # (the resolvable() check drops ones whose files are missing).
        return True

    # p6014-unique ids (not defined by MegaMod at all) stay in a root index;
    # MegaMod-defined ids AND all forced SIS/story overrides go into an
    # addons/p6014 pack that the campaign build loads LAST, so they override
    # both the MegaMod base index (uqm.rmp, inside the content zip) and the
    # mm-hd HD-pack indices.
    # Fallback safety net: an override is only kept when p6014 actually ships
    # a file for it (or MegaMod already has that path). Otherwise the id stays
    # on MegaMod's definition, so a missing p6014 asset can never blank a
    # screen or point at a non-existent file.
    with zipfile.ZipFile(hd) as z:
        hd_names = set(z.namelist())
    file_types = {"GFXRES", "FONTRES", "MUSICRES", "SOUNDRES", "BINTAB",
                  "STRTAB", "CONVERSATION", "SCRIPT", "COLORMAP"}

    def resolvable(addr):
        if ":" not in addr:
            return True
        typ, path = addr.split(":", 1)
        if typ not in file_types:
            return True
        src = p6014_source(p6, path)
        if src.exists():
            if src.suffix == ".ani":
                # an .ani without its first frame would draw nothing
                try:
                    frame = src.read_text().split()[0]
                except (IndexError, OSError):
                    return False
                return (src.parent / frame).exists()
            return True
        if path in mm_files or path in mm_dirs or path in hd_names:
            return True
        return (any(n.startswith(path + "/") for n in mm_files)
                or any(n.startswith(path + "/") for n in hd_names))

    dropped = []

    base_ids = {}
    override_ids = {}
    for k, v in p6_rmp.items():
        if not needed(k):
            continue
        if not resolvable(v):
            dropped.append(k)
            continue
        if k in SHIP_INDEX:
            addr = f"SHIP:{SHIP_INDEX[k]}"
        else:
            addr = v
        if k in mm_rmp or k in FORCE_IDS:
            override_ids[k] = addr
        else:
            base_ids[k] = addr
    # p6014's own uqm.rmp carries this one, but its .ani names lifehh-01.png
    # where the frames are lifehh-001.png, so it never linked and creature
    # type 30 had no art at all in SD. Map it and let the .ani get repaired.
    lifehh = p6 / "base" / "lander" / "bio" / "lifehh.ani"
    if lifehh.exists():
        base_ids.setdefault("graphics.life.30",
                            "GFXRES:base/lander/bio/lifehh.ani")

    (out / "p6014-extra.rmp").write_text(
        "".join(f"{k} = {v}\n" for k, v in sorted(base_ids.items())))
    campaign_addon = out / "addons" / "p6014"
    campaign_addon.mkdir()
    (campaign_addon / "p6014.rmp").write_text(
        "".join(f"{k} = {v}\n" for k, v in sorted(override_ids.items())))
    # p6014's own voice set (~40 MB, 139 lines for 9 races). Its voice.rmp
    # attaches the oggs + .ts timings to the CONVERSATION resources, so the
    # text and the voice have to stay in step; the paths are rewritten into the
    # campaign content and the index is dropped in the content root, where
    # loadIndices() picks it up after p6014-extra.rmp.
    voice_src = p6 / "addons" / "voice"
    if voice_src.is_dir():
        voice_dst = out / "addons" / "p6014-voice"
        voice_dst.mkdir(parents=True, exist_ok=True)
        for item in voice_src.rglob("*"):
            if not item.is_file():
                continue
            rel = item.relative_to(voice_src)
            target = voice_dst / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            if not target.exists() or target.stat().st_size != item.stat().st_size:
                target.write_bytes(item.read_bytes())
        voice_rmp = (voice_src / "voice.rmp").read_text()
        # Resource indices replace earlier definitions, so this one has to load
        # after uqm.rmp (root indices load in name order before the addons).
        (out / "zz-p6014-voice.rmp").write_text(
            voice_rmp.replace("addons/voice/", "addons/p6014-voice/"))

    entries = {**base_ids, **override_ids}

    def link_path(path):
        src = p6014_source(p6, path)
        dst = out / path
        if not src.exists():
            return False
        dst.parent.mkdir(parents=True, exist_ok=True)
        if src.is_dir():
            # A p6014 comm directory can be partially overridden by restored
            # files (slaverace art); merge both trees into a real directory.
            _materialize_dir(dst)
            for base in (p6 / path, P6014_RESTORED / path):
                if not base.is_dir():
                    continue
                for child in base.iterdir():
                    target = dst / child.name
                    if child.is_dir():
                        if not target.exists() and not target.is_symlink():
                            merge_restored_tree(child, target)
                    elif not target.exists() and not target.is_symlink():
                        os.symlink(child.resolve(), target)
            return True
        if not dst.exists() and not dst.is_symlink():
            os.symlink(src.resolve(), dst)
        # .ani files reference sibling frame images; link those too, otherwise
        # the MegaMod package's frames (different art) get picked up instead.
        if src.suffix == ".ani":
            stem = src.name.split(".")[0]
            for sib in src.parent.iterdir():
                if sib == src or not sib.is_file():
                    continue
                if sib.name.startswith(stem):
                    sdst = dst.parent / sib.name
                    if not sdst.exists() and not sdst.is_symlink():
                        os.symlink(sib.resolve(), sdst)
            # after the frames are in place: fix references that name a file
            # which does not exist but whose zero-padded form does (lifehh.ani)
            _repair_ani_refs(dst)
        return True

    dirs_linked = set()
    for k, v in entries.items():
        path = v.split(":", 1)[1]
        forced = k in FORCE_IDS or k in P6014_SD_IDS
        if not forced and (path in mm_files or path in mm_dirs):
            continue
        parts = path.split("/")
        if len(parts) >= 3 and parts[0] == "base" and (
                (parts[1] == "ships" and parts[2] in SHIPS) or
                (parts[1] == "comm" and parts[2] in COMMS)):
            top = "/".join(parts[:3])
            if top not in dirs_linked:
                link_path(top)
                dirs_linked.add(top)
        else:
            link_path(path)

    # Some p6014 comms (e.g. chmmr) are plain file overrides that are not
    # declared in its uqm.rmp; link their whole directories so their dialogue
    # wins over the MegaMod package.
    commroot = p6 / "base" / "comm"
    for c in (d.name for d in commroot.iterdir() if d.is_dir()):
        srcdir = commroot / c
        if not srcdir.is_dir():
            continue
        dstdir = out / "base" / "comm" / c
        dstdir.mkdir(parents=True, exist_ok=True)
        for f in srcdir.iterdir():
            if f.is_file() and not (dstdir / f.name).exists():
                os.symlink(f.resolve(), dstdir / f.name)

    # p6014 keeps its own SIS sidebar art (green ARM/DEF panels) and its
    # battle sprites in base/ships/flagship; link those files so the MegaMod
    # package's Vindicator label art does not win through the resource index.
    flag_root = p6 / "base" / "ships" / "flagship"
    if flag_root.is_dir():
        for f in flag_root.iterdir():
            if f.is_file():
                rel = f.relative_to(p6)
                dst = out / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                if not dst.exists() and not dst.is_symlink():
                    os.symlink(f.resolve(), dst)

    # p6014 cutscene resources (intro slides/text, ending, credits, spins) are
    # plain file overrides not declared in its uqm.rmp; link every file so the
    # campaign intro plays p6014's slides instead of MegaMod's.
    cutscene_root = p6 / "base" / "cutscene"
    if cutscene_root.is_dir():
        for f in cutscene_root.rglob("*"):
            if f.is_file():
                rel = f.relative_to(p6)
                dst = out / rel
                dst.parent.mkdir(parents=True, exist_ok=True)
                if not dst.exists() and not dst.is_symlink():
                    os.symlink(f.resolve(), dst)

    # Campaign intro/ending cutscenes were already linked as plain files
    # above; the loose files win by mount order over the package.
    # (p6014's cutscene ids that MegaMod never declared stay in base_ids.)

    # --- HD overlay ---
    hd_out = out / "addons" / "mm-hd"
    hd_out.mkdir()
    h4 = parse_rmp(p6 / "addons" / "hires4x" / "hires4x.rmp")
    hd_entries = {}
    for k, v in h4.items():
        if not k.startswith(tuple(f"ship.{s}." for s in SHIPS)):
            continue
        typ, path = v.split(":", 1)
        hd_entries[k] = f"{typ}:{path.replace('addons/hires4x/', 'addons/mm-hd/p6014-hd/')}"
    # HD must show the Explorer, not p6014's old Vindicator ("flagship" in
    # p6014's content): point the player ship's HD art at the explorer pack.
    for size, suffix in (("large", "big"), ("medium", "med"),
                         ("small", "sml")):
        hd_entries[f"ship.flagship.graphics.flagship.{size}"] = (
            "GFXRES:addons/p6014-hd/ships/explorer/"
            f"explorer-{suffix}.ani")
    hd_entries["ship.flagship.icons"] = (
        "GFXRES:addons/p6014-hd/ships/explorer/explorer-icons.ani")
    (hd_out / "p6014-hd-extra.rmp").write_text(
        "".join(f"{k} = {v}\n" for k, v in sorted(hd_entries.items())))
    for s in SHIPS:
        src = p6 / "addons" / "hires4x" / "ships" / s
        if not src.exists():
            continue
        dst = hd_out / "p6014-hd" / "ships" / s
        dst.parent.mkdir(parents=True, exist_ok=True)
        os.symlink(src.resolve(), dst)

    # --- p6014 2x art addon ---
    # p6014 ships a native 640x480 2x content pack. Loaded last in 2x builds
    # (see setup.c), mirroring p6014-hd for 4x.
    p62 = p6 / "addons" / "hires2x"
    if p62.is_dir():
        two = out / "addons" / "p6014-2x"
        two.mkdir(parents=True, exist_ok=True)
        rmp2 = (p62 / "hires2x.rmp").read_text()
        rmp2 = rmp2.replace("addons/hires2x/", "addons/p6014-2x/")
        # Drop entries whose p6014 file is missing (they are leftovers from
        # deleted assets); falling back to the SD/base id is correct.
        def rmp2_ok(line):
            if "=" not in line or line.lstrip().startswith("#"):
                return True
            _, value = line.split("=", 1)
            value = value.strip()
            if ":" not in value:
                return True
            typ, path = value.split(":", 1)
            if typ not in {"GFXRES", "FONTRES", "MUSICRES", "SOUNDRES",
                           "BINTAB", "STRTAB", "CONVERSATION", "SCRIPT",
                           "COLORMAP"}:
                return True
            if path.startswith("addons/p6014-2x/"):
                rel = path[len("addons/p6014-2x/"):]
                return ((p62 / rel).exists()
                        or (P6014_RESTORED / "addons" / "hires2x" / rel).exists())
            return True
        rmp2 = "".join(line for line in rmp2.splitlines(True) if rmp2_ok(line))
        (two / "p6014-2x.rmp").write_text(rmp2)
        merge_restored_rmp(two / "p6014-2x.rmp",
                           P6014_RESTORED / "addons" / "hires2x" / "hires2x-extra.rmp",
                           "addons/hires2x/", "addons/p6014-2x/")
        for entry in p62.iterdir():
            if entry.name == "hires2x.rmp":
                continue
            dst = two / entry.name
            if entry.is_dir() and entry.name == "cutscene":
                for f in entry.rglob("*"):
                    rel = f.relative_to(entry)
                    target = dst / rel
                    target.parent.mkdir(parents=True, exist_ok=True)
                    if f.suffix in (".txt", ".ani"):
                        target.write_text(f.read_text(errors="ignore").replace(
                            "addons/hires2x/", "addons/p6014-2x/"))
                    elif f.is_file() and not target.exists():
                        os.symlink(f.resolve(), target)
                continue
            if not dst.exists() and not dst.is_symlink():
                os.symlink(entry.resolve(), dst)
        merge_restored_tree(P6014_RESTORED / "addons" / "hires2x", two)

    # --- p6014 4x art addon ---
    # Loaded last in HD builds (see setup.c): covers campaign-specific 4x art
    # that MegaMod's HD pack does not have (intro slides, comm, SIS, menus).
    p6hd = p6 / "addons" / "hires4x"
    if p6hd.is_dir():
        hd2 = out / "addons" / "p6014-hd"
        hd2.mkdir(parents=True, exist_ok=True)
        rmp = (p6hd / "hires4x.rmp").read_text()
        rmp = rmp.replace("addons/hires4x/", "addons/p6014-hd/")
        # Only let the HD pack override art that genuinely belongs to the
        # campaign's own content: conversation portraits, ships, cutscenes.
        # MegaMod's SIS/menus/space/lander/battle art is laid out for its own
        # 4x geometry, so p6014 art there breaks layouts (black panels,
        # unresponsive menus). Everything else stays MegaMod HD.
        HD_KEEP_PREFIXES = ("comm.", "ship.", "slides.")
        # Lander-surface art.  The lander draws the scanned nodes with
        # DrawBatch() in its 4x map context, at 1:1 pixels (planets/lander.c
        # DoPlanetSide -> BuildObjectList/DrawBatch; the frames come from
        # load_life_form()/PlanetSideFrame in planets/scan.c), so a 1x frame
        # is a quarter-size icon in an HD mode.  p6014's 4x pack has the HD
        # versions of exactly the ids the campaign draws there:
        #   graphics.life.<n>   - bio-node creature icons.  n = 26..51 are
        #                         p6014's own southern/western creature types
        #                         (planets/lifeform.h NUM_B/NUM_C_CREATURE_TYPES,
        #                         picked by zone in p6014_gen_compat.c), which
        #                         MegaMod's HD pack does not cover (it stops at
        #                         graphics.life.25).
        #   graphics.circles_<x> - energy-node/ring art some generators put in
        #                         PlanetSideFrame[1] (the energy scan node).
        #   graphics.precbattleship - the Shofixti crash-site wreck, drawn in
        #                         the same PlanetSideFrame[1] slot.
        HD_KEEP_LANDER_PREFIXES = ("graphics.life.", "graphics.circles_")
        HD_KEEP_LANDER_IDS = {"graphics.precbattleship"}
        # HD uses MegaMod's own SIS/status/outfit art: it is drawn for
        # MegaMod's HD frame geometry, which the campaign's (p6014) SIS code
        # renders into. Only the Explorer itself stays p6014 art.
        HD_KEEP_EXTRA = {"graphics.flagship", "graphics.flagshipstatus",
                         "graphics.blueprints", "graphics.shipyard",
                         "ship.flagship.graphics.captain",
                         # hyperspace: p6014's hyper.c indexes these with its
                         # own frame layout (32 frames per set, colour/type
                         # offsets). With MegaMod's art the indices land on
                         # non-existent frames and nothing is drawn - stars and
                         # portals vanish from the main view (radar still works).
                         "graphics.hyperstars", "graphics.hypersuns",
                         "graphics.hyperholes", "graphics.npcbubble",
                         "graphics.orzspace", "graphics.orzspaceportal",
                         "graphics.segue_orzspaceportal"}

        def hd_has(line):
            key, _, value = line.partition("=")
            key = key.strip()
            if key in P6014_HD_EXCLUDE:
                return False
            if key in HD_KEEP_EXTRA or key in HD_KEEP_LANDER_IDS:
                return True
            keep_prefixes = (HD_KEEP_PREFIXES + HD_KEEP_LANDER_PREFIXES
                             + ("graphics.flagshipstatus", "graphics.flagship",
                                "ship.flagship.graphics.captain"))
            if not key.startswith(keep_prefixes):
                return False
            if ":" not in value:
                return True
            path = value.split(":", 1)[1].strip()
            if not path.startswith("addons/p6014-hd/"):
                return True
            src = p6hd / path[len("addons/p6014-hd/"):]
            return src.exists()

        rmp = "".join(line for line in rmp.splitlines(True) if hd_has(line))
        (hd2 / "p6014-hd.rmp").write_text(rmp)
        merge_restored_rmp(hd2 / "p6014-hd.rmp",
                           P6014_RESTORED / "addons" / "hires4x" / "hires4x-extra.rmp",
                           "addons/hires4x/", "addons/p6014-hd/")
        mm_hd_zip = hd
        mmod = {}
        if mm_hd_zip.exists():
            ui = hd2 / "ui"
            ui.mkdir(parents=True, exist_ok=True)
            mmod["graphics.flagshipstatus"] = (
                "GFXRES:addons/p6014-hd/ui/flagshipstatus-mmod.ani")
            # Use p6014's HD panel art, not its 1x art: the 1x frames have the
            # CAPTAIN/FUEL/CREW labels painted into them (with black label
            # backgrounds), which doubles up with the labels p6014's sis.c
            # draws and shows as black boxes. The HD frames are clean.
            # The Explorer panel art is 190x548 but only its top 411 rows are
            # laid out (p6014 places the SIS labels at 3x); crop that content
            # off so scaling it to MegaMod's 548-tall frame lines the labels up
            # with the panel's black areas again.
            # The Explorer painted into that panel is a nearest-neighbour
            # upscale and shows as hard pixel steps, so replace it with
            # p6014's smooth HD big-ship sprite: erase it over the panel's
            # display area (r > 0 pixels only) and blend the sprite into the
            # box the old silhouette occupied, which keeps the panel's
            # geometry and grid untouched.
            mmod_scale_ani(p6hd / "ui", "flagshipstatus.ani", mm_hd_zip,
                           "mm-hd/ui/flagshipstatus.ani", ui,
                           "flagshipstatus-mmod.ani", 252, 548, crop_top=411,
                           ship_sprite=(p6hd / "ships" / "explorer"
                                        / "explorer-big-000.png",
                                        (5, 86, 185, 385), (11, 151, 182, 322)))
            # Blueprints/shipyard art is rebuilt from p6014's 1x art at
            # MegaMod's 4x frame size, like the SIS panel and captain.
            # p6014's outfit art frame 1 is the Explorer's outfitting screen
            # (big ship portrait with FUEL/LANDERS); MegaMod's frame 1 is just
            # its hull-pieces layout, so the campaign must keep p6014's here.
            mmod["graphics.outfit"] = (
                "GFXRES:addons/p6014-hd/ui/outfit-mmod.ani")
            # Frame 0 (the Precursor flagship) is rebuilt from p6014's 1x art.
            mmod_scale_ani(p6 / "base" / "ui", "outfit.ani", mm_hd_zip,
                           "mm-hd/ui/outfit/outfit.ani", ui,
                           "outfit-mmod.ani", 972, 748)
            # Frame 1, the Explorer's own screen, comes from p6014's HD art.
            mmod_use_hd_frames(p6hd / "ui", "outfit.ani", ui,
                               "outfit-mmod.ani", (1,))
            mmod["graphics.blueprints"] = (
                "GFXRES:addons/p6014-hd/ui/blueprints-mmod.ani")
            mmod_scale_ani(p6 / "base" / "ui", "blueprints.ani", mm_hd_zip,
                           "mm-hd/ui/blueprints.ani", ui,
                           "blueprints-mmod.ani", 40, 24)
            # Frame 22 is the Explorer's blueprint.
            mmod_use_hd_frames(p6hd / "ui", "blueprints.ani", ui,
                               "blueprints-mmod.ani", (22,))
            mmod["graphics.shipyard"] = (
                "GFXRES:addons/p6014-hd/ui/shipyard-mmod.ani")
            mmod_scale_ani(p6 / "base" / "ui", "shipyard.ani", mm_hd_zip,
                           "mm-hd/ui/shipyard/shipyard.ani", ui,
                           "shipyard-mmod.ani", 980, 622)
            # The hangar itself, its two door halves and the power lines.
            # (The ship names, frames 3-23, stay rebuilt from 1x: their HD
            # versions are incomplete.)
            mmod_use_hd_frames(p6hd / "ui", "shipyard.ani", ui,
                               "shipyard-mmod.ani", (0, 1, 2, 24))
            # The starbase menu buttons are painted into the art, and p6014's
            # are sized for its smaller label font - at MegaMod's 4x label
            # metrics they overflow. Keep p6014's scenery (Procyon's blue
            # planet, not the red slave-shield backdrop) but paste MegaMod's
            # four buttons over its own.
            if mm_hd_zip.exists():
                with zipfile.ZipFile(mm_hd_zip) as z:
                    mm_base_png = ui / "mm-starbase-buttons-src.png"
                    mm_base_png.write_bytes(z.read("mm-hd/ui/starbase-000.png"))
                button_rects = []
                for row_top in (504, 580, 656, 732):
                    button_rects += [12, row_top, 547, row_top + 55]
                for name, src_png in (("starbase", "starbase-000.png"),
                                      ("starbase_procyon", "starbase.0b.png"),
                                      ("starbase_gaia", "starbase.0c.png")):
                    src = p6hd / "ui" / src_png
                    if not src.exists():
                        continue
                    out_png = ui / src_png.replace(".png", "-mmod.png")
                    _compose_rects(src, mm_base_png, out_png,
                                   button_rects)
                    ani = ui / (name + "-mmod.ani")
                    ani.write_text(
                        f"{out_png.name} -1 70 0 0\n"
                        "starbase.fake.png -2 0 -1280 -960\n")
                    mmod["graphics." + name] = (
                        "GFXRES:addons/p6014-hd/ui/" + ani.name)
                mm_base_png.unlink()

            sh = hd2 / "ships" / "flagship"
            sh.mkdir(parents=True, exist_ok=True)
            mmod["ship.flagship.graphics.captain"] = (
                "GFXRES:addons/p6014-hd/ships/flagship/flagship-cap-mmod.ani")
            mmod_scale_ani(p6 / "base" / "ships" / "flagship",
                           "flagship-cap.ani", mm_hd_zip,
                           "mm-hd/ships/flagship/flagship-cap.ani",
                           sh, "flagship-cap-mmod.ani", 232, 128)
        # The in-system flagship stamp also drives IP collision detection.
        # MegaMod draws it at its own 52x52 frame geometry with the hotspot
        # centred (26,26); collision uses the frame bounds, so keeping the
        # frame size and hotspot keeps gameplay identical.
        nav = hd2 / "nav"
        nav.mkdir(parents=True, exist_ok=True)
        if (p6hd / "nav" / "explorer_ip.ani").exists():
            mmod["graphics.flagship"] = (
                "GFXRES:addons/p6014-hd/nav/explorer_ip-mmod.ani")
            hd_ship = p6hd / "ships" / "explorer" / "explorer-big-000.png"
            if hd_ship.exists():
                # p6014's own nav frames are 1x art (33x36) and only get
                # blurrier when enlarged; rebuild the 16 headings from the HD
                # nose-up Explorer sprite instead.
                mmod_explorer_nav(
                    p6hd / "nav" / "explorer_ip.ani", hd_ship, mm_hd_zip,
                    "mm-hd/nav/flagship.ani", nav,
                    "explorer_ip-mmod.ani", 52, 52)
            else:
                mmod_scale_ani(p6 / "base" / "nav", "explorer_ip.ani",
                               mm_hd_zip, "mm-hd/nav/flagship.ani", nav,
                               "explorer_ip-mmod.ani", 52, 52, fit=True)

        # HD SIS/status/outfit panels come from MegaMod's HD pack. They are
        # re-declared here because this pack is loaded last, after the
        # campaign's SD (1x) p6014 overrides.
        HD_MM_UI_IDS = (
            "graphics.status", "graphics.activity", "graphics.playmenu",
            "graphics.meleemenu", "graphics.modulesmenu",
            "graphics.outfitmodules", "graphics.flagshipskeleton",
        )
        if mm_hd_zip.exists():
            with zipfile.ZipFile(mm_hd_zip) as z:
                mm_ui = parse_rmp_text(
                        z.read("mm-hd/mm-hd.rmp").decode("utf-8", "ignore"))
            append_rmp(hd2 / "p6014-hd.rmp", "".join(
                f"{key} = {mm_ui[key]}\n"
                for key in HD_MM_UI_IDS if key in mm_ui))

        # The HD pack's ship.* entries come from p6014's own rmp, where
        # ship.flagship is the old Vindicator hull. Point the player ship at
        # the Explorer art last, so this pack (loaded last) wins.
        ship_lines = "".join(
            "ship.flagship.graphics.flagship.%s = GFXRES:"
            "addons/p6014-hd/ships/explorer/explorer-%s.ani\n"
            % (size, suffix)
            for size, suffix in (("large", "big"), ("medium", "med"),
                                 ("small", "sml")))
        ship_lines += ("ship.flagship.icons = GFXRES:addons/p6014-hd/ships/"
                       "explorer/explorer-icons.ani\n")
        append_rmp(hd2 / "p6014-hd.rmp", ship_lines)

        if mmod:
            # drop the un-scaled definitions so the -mmod ones are unambiguous
            lines = []
            for line in (hd2 / "p6014-hd.rmp").read_text().splitlines(True):
                if line.split("=", 1)[0].strip() in mmod:
                    continue
                lines.append(line)
            (hd2 / "p6014-hd.rmp").write_text("".join(lines))
            append_rmp(hd2 / "p6014-hd.rmp", "\n" + "".join(
                f"{k} = {v}\n" for k, v in mmod.items()))

        if MMOD_SOURCES:
            # what each generated animation was built from (audit input: 4x
            # source = real HD detail, 1x source = enlarged SD art)
            (hd2 / "mmod-sources.txt").write_text(
                "".join(f"{name}\t{src}\n"
                        for name, src in sorted(MMOD_SOURCES.items())))

        for entry in p6hd.iterdir():
            if entry.name == "hires4x.rmp":
                continue
            dst = hd2 / entry.name
            if entry.is_dir() and entry.name == "cutscene":
                # Presentation scripts reference addon-relative paths; copy
                # them rewritten (their images stay symlinked).
                for f in entry.rglob("*"):
                    rel = f.relative_to(entry)
                    target = dst / rel
                    target.parent.mkdir(parents=True, exist_ok=True)
                    if f.suffix in (".txt", ".ani"):
                        target.write_text(f.read_text(errors="ignore").replace(
                            "addons/hires4x/", "addons/p6014-hd/"))
                    elif f.is_file() and not target.exists():
                        os.symlink(f.resolve(), target)
                continue
            if not dst.exists() and not dst.is_symlink():
                os.symlink(entry.resolve(), dst)
            elif entry.is_dir() and dst.is_dir():
                # the -mmod step creates some of these directories early;
                # merge the original tree into them instead of skipping it
                def merge(src, dst):
                    for child in src.iterdir():
                        target = dst / child.name
                        if child.is_dir() and target.is_dir():
                            merge(child, target)
                        elif not target.exists() and not target.is_symlink():
                            os.symlink(child.resolve(), target)

                merge(entry, dst)
        merge_restored_tree(P6014_RESTORED / "addons" / "hires4x", hd2)

    if dropped:
        print(f"fallback to MegaMod for {len(dropped)} unresolved ids: "
              f"{', '.join(sorted(dropped)[:8])}"
              f"{' ...' if len(dropped) > 8 else ''}")
    print(f"base ids: {len(entries)}, hd ids: {len(hd_entries)}")
    print(f"content assembled at {out}")

    # Content gate: audit the art we just assembled and refresh HD-AUDIT.md.
    # Warn only - a stale SD-in-HD finding must not stop content assembly -
    # but the report and the runtime warning list it produces are always
    # regenerated so the game and the repo agree with the content on disk.
    audit = ROOT / "tools" / "audit-hd-content.py"
    if audit.exists():
        cmd = [sys.executable, str(audit),
               "--content", str(out), "--mm", str(mm), "--p6014", str(p6),
               "--report", str(ROOT / "HD-AUDIT.md"),
               "--runtime-list", str(out / "p6014-sd-audit.txt"),
               "--warn-only"]
        try:
            subprocess.run(cmd, check=False)
        except OSError as exc:
            print(f"HD audit skipped: {exc}")
    else:
        print("HD audit skipped: tools/audit-hd-content.py not found")


def parse_rmp_text(text):
    d = {}
    for line in text.splitlines():
        line = line.strip()
        if "=" in line and not line.startswith("#"):
            k, v = line.split("=", 1)
            d[k.strip()] = v.strip()
    return d


if __name__ == "__main__":
    main()

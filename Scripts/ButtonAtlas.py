#!/usr/bin/env python3
"""
ButtonAtlas.py - builds the controller-button atlas that RiotFix carries inside the DLL.

Input is the artwork sheet of each controller family (a PNG with the icons packed on a grid, 2x the size the game draws
them at). All families share ONE page, because the game is handed one texture (5_014c) and the family of the pad is not
known when the fonts are made. For every icon the script
  - cuts it out of the sheet (the rectangles are in the tables below, and every opaque pixel must belong to one),
  - gives it a whole number of game units (the page is declared Shrink times smaller than it is, see Docs/Textures.md),
  - places it in a cell that starts on a 4-pixel boundary and keeps at least 2 transparent pixels on every side
    (the game's textures are block-compressed in 4x4 blocks, and the filter looks one pixel past an icon),
  - gives the transparent pixels the colour of the nearest icon pixel, so filtering never pulls in black,
  - compresses the page as BC3 (DXT5), top row first, exactly the data of a .dds without its header.
It writes Source/RiotButtonAtlas.c (the blocks and one table of glyphs per family) and, if asked, a .dds and a .png to
look at. The inputs are named after the enum in Source/RiotPad.c, which the script reads, so the two cannot drift.

    python3 Scripts/ButtonAtlas.py PlayStation=Assets/PlaystationButtons.png Xbox=Assets/XboxButtons.png [--preview Build/Atlas]

Licence: MIT
"""
import argparse
import io
import os
import re
import struct
import sys

import numpy as np
import scipy.ndimage as ndi
from PIL import Image
import etcpak

Root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# Name of the input, then the rectangle (x0, y0, x1, y1) that holds its icon in the 2x sheet. Which icon is which was
# read off the sheet by eye; the Create / Options pills are the two tilted ones at the top right, left to right.
PlayStationIcons = [
    ("PadSouth",           (0,   0,   40,  40)),    # Cross
    ("PadWest",            (40,  0,   80,  40)),    # Square
    ("PadNorth",           (80,  0,   120, 40)),    # Triangle
    ("PadEast",            (120, 0,   160, 40)),    # Circle
    ("PadBack",            (160, 0,   200, 20)),    # Create (the left pill)
    ("PadStart",           (200, 0,   240, 20)),    # Options (the right pill)
    ("PadLeftShoulder",    (0,   40,  40,  80)),    # L1
    ("PadRightShoulder",   (40,  40,  80,  80)),    # R1
    ("PadLeftTrigger",     (80,  40,  120, 80)),    # L2
    ("PadRightTrigger",    (120, 40,  160, 80)),    # R2
    ("PadLeftStickAny",    (160, 40,  200, 80)),    # L
    ("PadRightStickAny",   (200, 40,  240, 80)),    # R
    ("PadLeftUp",          (0,   80,  40,  120)),
    ("PadLeftDown",        (40,  80,  80,  120)),
    ("PadLeftLeft",        (80,  80,  120, 120)),
    ("PadLeftRight",       (120, 80,  160, 120)),
    ("PadRightUp",         (160, 80,  200, 120)),
    ("PadRightDown",       (200, 80,  240, 120)),
    ("PadRightLeft",       (0,   120, 40,  160)),
    ("PadRightRight",      (40,  120, 80,  160)),
    ("PadLeftStickButton", (80,  120, 120, 160)),   # L3
    ("PadRightStickButton", (120, 120, 160, 160)),  # R3
    ("PadDpadLeft",        (160, 120, 200, 160)),
    ("PadDpadDown",        (200, 120, 240, 160)),
    ("PadDpadRight",       (0,   160, 40,  200)),
    ("PadDpadUp",          (40,  160, 80,  200)),
    ("PadDpadAny",         (80,  160, 120, 200)),
]
# The Xbox sheet is a 6 x 5 grid of cells 42.67 x 51.2 pixels (the cells are only a guide, see CutIcons). Its first row is
# A, X, Y, B, then Menu (the three bars, which is Start) and View (the two boxes, which is Back); the rest follows the
# PlayStation's order: shoulders, triggers, the sticks, the d-pad pieces.
Columns = [0, 43, 86, 128, 171, 213, 256]
Rows = [0, 51, 102, 154, 205, 256]
XboxOrder = ["PadSouth", "PadWest", "PadNorth", "PadEast", "PadStart", "PadBack",
             "PadLeftShoulder", "PadRightShoulder", "PadLeftTrigger", "PadRightTrigger", "PadLeftStickAny", "PadRightStickAny",
             "PadLeftUp", "PadLeftDown", "PadLeftLeft", "PadLeftRight", "PadRightUp", "PadRightDown",
             "PadRightLeft", "PadRightRight", "PadLeftStickButton", "PadRightStickButton", "PadDpadLeft", "PadDpadDown",
             "PadDpadRight", "PadDpadUp", "PadDpadAny"]
XboxIcons = [(n, (Columns[i % 6], Rows[i // 6], Columns[i % 6 + 1], Rows[i // 6 + 1])) for i, n in enumerate(XboxOrder)]

# Per family: RiotPad's family number (see RiotButtons.h), the icons, and the icons drawn larger than the sheet's own
# pixels. The PlayStation's Create / Options pills are 10x20 in the sheet, which is 5x10 game units once the page is
# declared half its size: 0.6.28g showed them as an almost invisible sliver. Magnified by 2 they are 10x20 units, as
# tall as the face buttons (a choice of size, not of art).
Families = {
    "PlayStation": (2, PlayStationIcons, {"PadBack": 2, "PadStart": 2}),
    "Xbox": (1, XboxIcons, {}),
}

Gutter = 2          # transparent pixels kept on every side of an icon
Block = 4


def InputNames():
    text = open(os.path.join(Root, "Source", "RiotPad.c"), encoding="utf-8").read()
    body = re.search(r"enum \{(.*?)PadInputCount", text, re.S).group(1)
    body = re.sub(r"/\*.*?\*/", "", body, flags=re.S)
    return [n for n in re.findall(r"\bPad\w+", body)]


def Align(value):
    return (value + Block - 1) // Block * Block


def CutIcons(sheet, icons):
    """Cuts every icon out of the sheet. The rectangles only say which cell an icon is in: a piece of artwork (a
    connected run of opaque pixels) belongs to the icon whose cell holds most of it, even when a corner pokes into the
    next cell (the Xbox sheet's LT does). Icons that touch and so make one piece (LB and RB do, and most of the
    PlayStation sheet) are split along the cells instead."""
    rgba = np.array(sheet)
    pieces, count = ndi.label(rgba[:, :, 3] > 0, structure=np.ones((3, 3)))
    owner = np.full(pieces.shape, -1)
    for piece in range(1, count + 1):
        mask = pieces == piece
        total = int(mask.sum())
        shares = [int(mask[y0:y1, x0:x1].sum()) for _, (x0, y0, x1, y1) in icons]
        big = [i for i, share in enumerate(shares) if share * 2 > total]
        if big:
            owner[mask] = big[0]
        else:
            for i, (_, (x0, y0, x1, y1)) in enumerate(icons):
                part = np.zeros_like(mask); part[y0:y1, x0:x1] = True
                owner[mask & part & (owner < 0)] = i
    if ((rgba[:, :, 3] > 0) & (owner < 0)).any():
        sys.exit("some opaque pixels of the sheet belong to no icon")
    cut = []
    for i, (name, _) in enumerate(icons):
        ys, xs = np.where(owner == i)
        if len(xs) == 0:
            sys.exit("icon %s: its cell is empty" % name)
        piece = rgba.copy()
        piece[owner != i] = 0
        cut.append((name, Image.fromarray(piece, "RGBA").crop((xs.min(), ys.min(), xs.max() + 1, ys.max() + 1))))
    return cut


def Reduce(image, scale):
    width = max(1, (image.width + scale - 1) // scale)
    height = max(1, (image.height + scale - 1) // scale)
    return image.convert("RGBa").resize((width, height), Image.BOX).convert("RGBA")


def Pack(cells, width, height):
    """MaxRects packing (best short side fit), biggest first. Returns {index: (x, y)} or None when it does not fit."""
    free = [(0, 0, width, height)]
    places = {}
    for i in sorted(range(len(cells)), key=lambda i: (-cells[i][0] * cells[i][1], -cells[i][1], i)):
        w, h = cells[i]
        best = None
        for (fx, fy, fw, fh) in free:
            if w <= fw and h <= fh:
                key = (min(fw - w, fh - h), max(fw - w, fh - h), fy, fx)
                if best is None or key < best[0]:
                    best = (key, fx, fy)
        if best is None:
            return None
        _, x, y = best
        places[i] = (x, y)
        split = []
        for (fx, fy, fw, fh) in free:
            if x >= fx + fw or x + w <= fx or y >= fy + fh or y + h <= fy:
                split.append((fx, fy, fw, fh))
                continue
            if x > fx:
                split.append((fx, fy, x - fx, fh))
            if x + w < fx + fw:
                split.append((x + w, fy, fx + fw - x - w, fh))
            if y > fy:
                split.append((fx, fy, fw, y - fy))
            if y + h < fy + fh:
                split.append((fx, y + h, fw, fy + fh - y - h))
        free = [r for r in split
                if not any(o != r and o[0] <= r[0] and o[1] <= r[1] and o[0] + o[2] >= r[0] + r[2]
                           and o[1] + o[3] >= r[1] + r[3] for o in split)]
    return places


def BleedColour(rgba):
    """Gives fully transparent pixels the colour of the nearest opaque one."""
    visible = rgba[:, :, 3] > 0
    if visible.all() or not visible.any():
        return rgba
    _, (iy, ix) = ndi.distance_transform_edt(~visible, return_indices=True)
    out = rgba.copy()
    out[:, :, :3] = rgba[iy, ix, :3]
    return out


def DdsBytes(width, height, blocks):
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x80000       # caps, height, width, pixel format, linear size
    header = struct.pack("<4sIIIIIII44s", b"DDS ", 124, flags, height, width, len(blocks), 0, 0, b"\0" * 44)
    pixel = struct.pack("<II4sIIIII", 32, 0x4, b"DXT5", 0, 0, 0, 0, 0)
    caps = struct.pack("<IIIII", 0x1000, 0, 0, 0, 0)
    return header + pixel + caps + blocks


def Main():
    ap = argparse.ArgumentParser()
    ap.add_argument("sheets", nargs="+", help="Family=sheet.png, one per family (%s)" % ", ".join(Families))
    ap.add_argument("--scale", type=int, default=1, help="how many times the icons of the sheet are reduced before they go in the page (default 1: none)")
    ap.add_argument("--shrink", type=int, default=2, help="real texels per game unit: the game is told the page is this much smaller than it is, "
                    "so an icon of N units samples N * shrink texels (default 2; see Docs/Textures.md)")
    ap.add_argument("--preview", help="path without extension: writes .dds and .png next to it")
    args = ap.parse_args()
    names = InputNames()
    shrink = args.shrink

    reduced = []        # (family, input name, picture)
    for item in args.sheets:
        family, _, path = item.partition("=")
        if family not in Families or not path:
            sys.exit("expected Family=sheet.png with Family one of: %s" % ", ".join(Families))
        _, icons, magnify = Families[family]
        sheet = Image.open(path).convert("RGBA")
        for n, im in CutIcons(sheet, icons):
            im = Reduce(im, args.scale)
            if n in magnify:
                im = im.convert("RGBa").resize((im.width * magnify[n], im.height * magnify[n]), Image.LANCZOS).convert("RGBA")
            padded = Image.new("RGBA", (-(-im.width // shrink) * shrink, -(-im.height // shrink) * shrink), (0, 0, 0, 0))
            padded.paste(im, (0, 0))          # a whole number of game units, so the table is exact
            reduced.append((family, n, padded))
    cells = [(Align(im.width + 2 * Gutter), Align(im.height + 2 * Gutter)) for _, _, im in reduced]
    size = None
    for side in (64, 128, 256, 512, 1024):
        places = Pack(cells, side, side)
        if places:
            size = side
            break
    if not size:
        sys.exit("the icons do not fit in 1024x1024")
    if size // shrink > 256:
        sys.exit("the page would be declared %d units wide; a glyph's x is one byte" % (size // shrink))

    page = np.zeros((size, size, 4), np.uint8)
    glyphs = {}         # family -> [(input index, name, x, y, w, h)] in game units
    for i, (family, name, im) in enumerate(reduced):
        cx, cy = places[i]
        x, y = cx + Gutter, cy + Gutter     # a multiple of shrink: cells start on a block boundary, the gutter is 2
        assert x % shrink == 0 and y % shrink == 0, "the gutter must be a multiple of --shrink"
        page[y:y + im.height, x:x + im.width] = np.array(im)
        glyphs.setdefault(family, []).append((names.index(name), name, x // shrink, y // shrink, im.width // shrink, im.height // shrink))
    page = BleedColour(page)

    blocks = etcpak.compress_bc3(page.tobytes(), size, size)
    assert len(blocks) == size * size, len(blocks)
    back = np.array(Image.open(io.BytesIO(DdsBytes(size, size, blocks))).convert("RGBA"))   # Pillow's own decoder
    error = np.abs(back[:, :, 3].astype(int) - page[:, :, 3]).max()

    out = os.path.join(Root, "Source", "RiotButtonAtlas.c")
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("/*\n * Generated by Scripts/ButtonAtlas.py from the artwork of %s; do not edit by hand.\n"
                " * One %dx%d page of BC3 blocks (top row first) and, per family, where each input's icon is in it, in game\n"
                " * units of %d texels (the game is told the page is %dx%d).\n */\n"
                % (", ".join(glyphs), size, size, shrink, size // shrink, size // shrink))
        f.write('#include "RiotButtons.h"\n\n')
        f.write("static const unsigned char Blocks[%d] = {\n" % len(blocks))
        for i in range(0, len(blocks), 16):
            f.write("    " + ",".join("0x%02X" % b for b in blocks[i:i + 16]) + ",\n")
        f.write("};\n\n")
        for family in glyphs:
            f.write("static const ButtonGlyph %sGlyphs[] = {\n" % family)
            for index, name, x, y, w, h in sorted(glyphs[family]):
                f.write("    { %2d, %3d, %3d, %2d, %2d },   /* %s */\n" % (index, x, y, w, h, name))
            f.write("};\n\n")
        f.write("static const ButtonFamilyArt Families[] = {\n")
        for family in glyphs:
            f.write("    { \"%s\", %d, %sGlyphs, %d },\n" % (family, Families[family][0], family, len(glyphs[family])))
        f.write("};\n\n")
        f.write("const ButtonAtlas ButtonArt = { %d, %d, Blocks, sizeof Blocks, Families, %d };\n" % (size, shrink, len(glyphs)))
    print("%s: %d icons in a %dx%d page, %d bytes of blocks, largest alpha error %d -> %s"
          % (", ".join("%s %d" % (f, len(g)) for f, g in glyphs.items()), len(reduced), size, size, len(blocks), error, os.path.relpath(out, Root)))

    if args.preview:
        with open(args.preview + ".dds", "wb") as f:
            f.write(DdsBytes(size, size, blocks))
        shown = Image.new("RGBA", (size, size), (70, 70, 70, 255))
        shown.alpha_composite(Image.fromarray(back, "RGBA"))
        shown.resize((size * 2, size * 2), Image.NEAREST).save(args.preview + ".png")


if __name__ == "__main__":
    Main()

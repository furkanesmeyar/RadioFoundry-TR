#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 The RadioFoundry Authors
# Copyright (c) 2026 Furkan Esmeyar TA1XF
"""Build the six Turkish letters of ISO 8859-9 (G with breve, I with dot above, S with cedilla, both cases) for every
font that has Latin-1 glyphs, from the glyphs the font already has, and write core/ui/fonts/turkish.inc.

    tools/turkishglyphs.py              write core/ui/fonts/turkish.inc
    tools/turkishglyphs.py --show       print the glyphs as text, to look at them
    tools/turkishglyphs.py --check      fail when turkish.inc is out of date with the fonts

ISO 8859-9 is Latin-1 with these six letters in place of Eth, Y acute and Thorn (both cases). A build with
CONFIG_LANG_TR draws those bytes with the glyphs written here (core/ui/fonts.c). Each letter is put together from the
font's own glyphs, so it matches the font's weight and size:

| Letter | Made from |
|---|---|
| S, s with cedilla | S / s plus the cedilla of C / c with cedilla (C cedilla minus C) |
| dotless i | i without its dot (the ink above the first blank row) |
| I with dot above | I plus the dot of i, placed on the rows the acute of I acute takes |
| G, g with breve | G / g plus a breve drawn where the diaeresis of U / u with diaeresis sits |
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONT_DIR = os.path.join(ROOT, "core", "ui", "fonts")
OUT = os.path.join(FONT_DIR, "turkish.inc")
EXTRAS = 4		# core/ui/font.h GLYPH_EXTRA_COUNT
# Output order: the Latin-1 byte each glyph replaces, and the letter
LETTERS = [(0xD0, "Ğ"), (0xDD, "İ"), (0xDE, "Ş"), (0xF0, "ğ"), (0xFD, "ı"), (0xFE, "ş")]


def read_font(path):
    src = open(path, encoding="utf-8").read()
    name = os.path.basename(path)[:-4]
    up = name.upper()
    val = lambda k: int(re.search(r"#define %s_%s (\w+)" % (up, k), src).group(1).rstrip("u"), 0)
    if not val("LATIN1"):
        return None

    def array(kind):
        body = re.search(r"%s_%s\[\] = \{(.*?)\n\};" % (name, kind), src, re.S).group(1)
        nums = []
        for line in body.splitlines():
            line = line.split("//")[0].strip()
            if line.startswith("#") or not line:
                continue
            nums += [int(v, 0) for v in line.split(",") if v.strip()]
        return nums
    f = {"name": name, "w": val("W"), "h": val("H"), "bpp": val("BPP"), "bits": array("bits"), "index": array("index")}
    return f


def slot(code):
    if 0x20 <= code < 0x7F:
        return code - 0x20
    return 95 + EXTRAS + code - 0xA0


def glyph(f, ch):
    """The cell of one character: h rows of w values (0..1, or 0..3 at 2 bpp)"""
    w, h, bpp = f["w"], f["h"], f["bpp"]
    o = f["index"][slot(ord(ch))]
    top, rows = f["bits"][o], f["bits"][o + 1]
    stride = (w * bpp + 7) // 8
    per = 8 // bpp
    cell = [[0] * w for _ in range(h)]
    for r in range(rows):
        row = f["bits"][o + 2 + r * stride:o + 2 + (r + 1) * stride]
        for x in range(w):
            b = row[x // per]
            cell[top + r][x] = b >> (8 - bpp * (x % per + 1)) & ((1 << bpp) - 1)
    return cell


def union(a, b):
    return [[max(p, q) for p, q in zip(ra, rb)] for ra, rb in zip(a, b)]


def minus(a, b):
    """What a has and b doesn't"""
    return [[p if q == 0 else 0 for p, q in zip(ra, rb)] for ra, rb in zip(a, b)]


def ink_rows(c):
    return [y for y, row in enumerate(c) if any(row)]


def ink_cols(c):
    return [x for x in range(len(c[0])) if any(row[x] for row in c)]


def shift(c, dy, dx):
    h, w = len(c), len(c[0])
    out = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            if c[y][x] and 0 <= y + dy < h and 0 <= x + dx < w:
                out[y + dy][x + dx] = c[y][x]
    return out


def i_dot(f):
    """The dot of i, and i without it: the ink above the first blank row under the top of the glyph"""
    i = glyph(f, "i")
    rows = ink_rows(i)
    top = rows[0]
    y = top
    while y < len(i) and any(i[y]):
        y += 1
    dot = [row[:] if r < y else [0] * len(row) for r, row in enumerate(i)]
    rest = [[0] * len(row) if r < y else row[:] for r, row in enumerate(i)]
    return dot, rest


def breve(f, base, umlaut):
    """A breve on the rows the diaeresis of umlaut (U or u with diaeresis) takes over base: a cup as wide as the dots"""
    d = minus(glyph(f, umlaut), glyph(f, base))
    rows, cols = ink_rows(d), ink_cols(d)
    if not rows:
        raise SystemExit("%s: the diaeresis of %r doesn't stand clear of %r" % (f["name"], umlaut, base))
    ink = (1 << f["bpp"]) - 1
    h, w = len(d), len(d[0])
    out = [[0] * w for _ in range(h)]
    r0, r1, c0, c1 = rows[0], rows[-1], cols[0], cols[-1]
    if r1 == r0 and r0 > 0 and not any(glyph(f, base)[r0 - 1]):
        r0 -= 1		# one row of dots: take the row above too, so the breve reads as a cup, not a bar
    if r1 == r0:
        out[r0][c0] = out[r0][c1] = ink	# one row: the two horns of the cup, which tell it from a bar
        return out
    for y in range(r0, r1 + 1):
        if y < r1:
            out[y][c0] = out[y][c1] = ink
        else:
            for x in range(c0 + 1, c1):
                out[y][x] = ink
    return out


def build(f):
    """The six letters, in LETTERS order"""
    g = {}
    g["Ş"] = union(glyph(f, "S"), minus(glyph(f, "Ç"), glyph(f, "C")))
    g["ş"] = union(glyph(f, "s"), minus(glyph(f, "ç"), glyph(f, "c")))
    dot, dotless = i_dot(f)
    g["ı"] = dotless
    # I with dot above: the dot of i moved onto the bottom row of the acute of I acute, centered on I's stem
    cap = glyph(f, "I")
    # A cell with no room above the capitals (JetBrains Mono 6x12) draws Í as I and Ü as U: İ and Ğ follow the font
    acute = minus(glyph(f, "Í"), cap)
    if ink_rows(acute) and ink_rows(acute)[-1] < ink_rows(cap)[0]:	# the font may squash Í's I instead
        dy = ink_rows(acute)[-1] - ink_rows(dot)[-1]
        cc, dc = ink_cols(cap), ink_cols(dot)
        dx = (cc[0] + cc[-1]) // 2 - (dc[0] + dc[-1]) // 2
        g["İ"] = union(cap, shift(dot, dy, dx))
    else:
        # The font draws no acute here, but a blank row above the capital takes a one-row dot, which tells İ from I
        g["İ"] = [row[:] for row in cap]
        top, cc = ink_rows(cap)[0], ink_cols(cap)
        if top > 0:
            g["İ"][top - 1][(cc[0] + cc[-1]) // 2] = (1 << f["bpp"]) - 1
    G = glyph(f, "G")
    if ink_rows(minus(glyph(f, "Ü"), glyph(f, "U"))):
        g["Ğ"] = union(G, breve(f, "U", "Ü"))
    else:
        # As İ: a one-row breve (its horns) on the blank row above
        g["Ğ"] = [row[:] for row in G]
        top, gc = ink_rows(G)[0], ink_cols(G)
        if top > 0:
            g["Ğ"][top - 1][gc[0] + 1] = g["Ğ"][top - 1][gc[-1] - 1] = (1 << f["bpp"]) - 1
    g["ğ"] = union(glyph(f, "g"), breve(f, "u", "ü"))
    return [g[ch] for _, ch in LETTERS]


def encode(f, cell):
    w, bpp = f["w"], f["bpp"]
    stride = (w * bpp + 7) // 8
    per = 8 // bpp
    rows = ink_rows(cell)
    if not rows:
        return [0, 0]
    top, n = rows[0], rows[-1] - rows[0] + 1
    out = [top, n]
    for row in cell[top:top + n]:
        for b in range(stride):
            v = 0
            for k in range(per):
                x = b * per + k
                if x < w:
                    v |= row[x] << (8 - bpp * (k + 1))
            out.append(v)
    return out


def fonts():
    out = []
    for path in sorted(os.listdir(FONT_DIR)):
        if path.endswith(".inc") and path != "turkish.inc":
            f = read_font(os.path.join(FONT_DIR, path))
            if f:
                out.append(f)
    return out


def generate():
    # The bitmaps are derived from the fonts, so they carry the fonts' licenses and copyrights, as the .inc files
    # they come from do (LICENSES/BSD-2-Clause.txt, LICENSES/OFL-1.1.txt); the arrangement is ours
    # REUSE-IgnoreStart: a header written into the generated file, not this file's
    lines = ["// SPDX-License-Identifier: BSD-2-Clause AND OFL-1.1",
             "// SPDX-FileCopyrightText: 2018-2024, Frederic Cambus (the Spleen glyphs)",
             "// SPDX-FileCopyrightText: 2020 The JetBrains Mono Project Authors (https://github.com/JetBrains/JetBrainsMono)",
             "// SPDX-FileCopyrightText: 2026 The RadioFoundry Authors (the composition)",
             "// SPDX-FileCopyrightText: 2026 Furkan Esmeyar TA1XF (the composition)",
             "//",
             "// Generated by tools/turkishglyphs.py from the fonts beside it. Do not edit.",
             "// The six Turkish letters of ISO 8859-9 for each font with Latin-1 glyphs, made from that font's own glyphs:",
             "// " + " ".join("0x%02X %s" % (b, ch) for b, ch in LETTERS) + ". Same glyph format as the fonts (font.h)",
             "// The spleen_* tables are derived from Spleen (BSD-2-Clause, LICENSES/BSD-2-Clause.txt), the jbmono_* tables",
             "// from JetBrains Mono (OFL-1.1, LICENSES/OFL-1.1.txt): each under its font's license, as the .inc file it",
             "// comes from, whose header has the full notice",
             ""]
    # REUSE-IgnoreEnd
    for f in fonts():
        data, index = [], []
        for ch_cell, (b, ch) in zip(build(f), LETTERS):
            index.append(len(data))
            data += encode(f, ch_cell)
        guard = "CONFIG_FONT_AA" if f["name"].startswith("jbmono") else None
        if f["name"].endswith("16x32"):
            guard = (guard + " && " if guard else "") + "CONFIG_FONT_XL"
        if f["name"].endswith("9x18"):
            guard = "CONFIG_FONT_AA && CONFIG_FONT_BIG"
        if f["name"].startswith("spleen"):
            guard = ("(!CONFIG_FONT_AA || defined(FONT_BOTH))" + (" && CONFIG_FONT_XL" if "16x32" in f["name"] else ""))
        lines.append("#if %s" % guard)
        lines.append("static const uint8_t %s_tr_bits[] = {" % f["name"])
        o = 0
        for (b, ch) in LETTERS:
            n = (index[LETTERS.index((b, ch)) + 1] if LETTERS.index((b, ch)) + 1 < len(index) else len(data)) - o
            lines.append("\t" + ",".join("0x%02X" % v for v in data[o:o + n]) + ",\t// U+%04X %s" % (ord(ch), ch))
            o += n
        lines.append("};")
        lines.append("static const uint16_t %s_tr_index[] = { %s };" % (f["name"], ",".join(map(str, index))))
        lines.append("#endif")
        lines.append("")
    return "\n".join(lines)


def show():
    for f in fonts():
        print("%s (%dx%d, %d bpp)" % (f["name"], f["w"], f["h"], f["bpp"]))
        cells = build(f)
        chars = " .+#" if f["bpp"] == 2 else " #"
        for y in range(f["h"]):
            print("  ".join("".join(chars[v] for v in c[y]) for c in cells))
        print()


def main():
    args = sys.argv[1:]
    if args == ["--show"]:
        show()
        return 0
    text = generate()
    if args == ["--check"]:
        cur = open(OUT, encoding="utf-8").read() if os.path.exists(OUT) else ""
        if cur != text:
            print("turkishglyphs: %s is out of date: run tools/turkishglyphs.py" % os.path.relpath(OUT, ROOT),
                  file=sys.stderr)
            return 1
        return 0
    if args:
        sys.stderr.write(__doc__)
        return 2
    with open(OUT, "w", encoding="utf-8") as fh:
        fh.write(text)
    print("wrote %s" % os.path.relpath(OUT, ROOT))
    return 0


if __name__ == "__main__":
    sys.exit(main())

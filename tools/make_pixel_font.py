#!/usr/bin/env python3
"""Builds web/matnes-pixel.ttf, the project's own 5x7 pixel font (CC0).

The glyph shapes are the same as the native debugger/menu font in
src/debug_view.cpp, plus a few characters the web page needs (Swedish
ÅÄÖ, quotes, ';', '&', '@', '|', '~'). Each lit pixel becomes a square in the
TrueType outline: one pixel = 128 units, cell 6 x 8 pixels (em = 1024).
Lower case is drawn with the upper case shapes. No external tools needed.

  python3 tools/make_pixel_font.py web/matnes-pixel.ttf
"""
import re
import struct
import sys
from pathlib import Path

PIXEL = 128
ADVANCE = 6 * PIXEL
ASCENT = 7 * PIXEL      # Row 0 top; the baseline is below row 6.
DESCENT = 2 * PIXEL


def native_glyphs():
    """Reads the 5x7 glyph table from src/debug_view.cpp (single source)."""
    source = (Path(__file__).resolve().parent.parent / "src/debug_view.cpp").read_text()
    glyphs = {}
    for char, rows in re.findall(r"\{'(\\?.)', \"([01]{35})\"\}", source):
        glyphs[char.replace("\\'", "'")] = rows
    return glyphs


EXTRA = {
    # Capital height: the ring or dots sit directly on a 5-6 row body, so
    # ÅÄÖ read as capitals next to the 7-row letters (also used for åäö).
    'Å': "00100010100111010001111111000110001",
    'Ä': "01010011101000110001111111000110001",
    'Ö': "01010011101000110001100011000101110",
    'É': "00010001001111110000111101000011111",
    '"': "01010010100101000000000000000000000",
    ';': "00000011000110000000011000010001000",
    '&': "01100100101010001000101011001001101",
    '@': "01110100011011110101101111000001110",
    '|': "00100001000010000100001000010000100",
    '~': "00000000000100010101000100000000000",
}


def contours_for(rows):
    """One rectangle per horizontal run of lit pixels in each row."""
    out = []
    for r in range(7):
        line = rows[r * 5:(r + 1) * 5]
        c = 0
        while c < 5:
            if line[c] != '1':
                c += 1
                continue
            start = c
            while c < 5 and line[c] == '1':
                c += 1
            x0, x1 = start * PIXEL, c * PIXEL
            y1 = (7 - r) * PIXEL
            y0 = y1 - PIXEL
            out.append([(x0, y0), (x0, y1), (x1, y1), (x1, y0)])  # Clockwise in y-up space.
    return out


def glyph_data(contours):
    if not contours:
        return b""
    xs = [x for c in contours for x, _ in c]
    ys = [y for c in contours for _, y in c]
    data = struct.pack(">hhhhh", len(contours), min(xs), min(ys), max(xs), max(ys))
    end = -1
    for c in contours:
        end += len(c)
        data += struct.pack(">H", end)
    data += struct.pack(">H", 0)  # No instructions.
    points = [p for c in contours for p in c]
    data += bytes([0x01] * len(points))  # On-curve, 16-bit deltas.
    px = py = 0
    xd, yd = b"", b""
    for x, y in points:
        xd += struct.pack(">h", x - px)
        yd += struct.pack(">h", y - py)
        px, py = x, y
    data += xd + yd
    if len(data) % 4:
        data += b"\0" * (4 - len(data) % 4)
    return data


def checksum(data):
    data += b"\0" * ((4 - len(data) % 4) % 4)
    return sum(struct.unpack(f">{len(data) // 4}I", data)) & 0xFFFFFFFF


def build(path):
    glyphs = native_glyphs()
    glyphs.update(EXTRA)
    shapes = {' ': ""}
    for char, rows in glyphs.items():
        shapes[char] = rows
        if char.isalpha() and char.lower() != char:
            shapes.setdefault(char.lower(), rows)
    chars = sorted(shapes, key=ord)
    order = [None] + chars  # Glyph 0: .notdef (a hollow box).
    notdef = [[(0, 0), (0, 7 * PIXEL), (5 * PIXEL, 7 * PIXEL), (5 * PIXEL, 0)]]
    glyf, loca = b"", [0]
    max_points = max_contours = 0
    for item in order:
        contours = notdef if item is None else contours_for(shapes[item]) if shapes[item] else []
        max_points = max(max_points, sum(len(c) for c in contours))
        max_contours = max(max_contours, len(contours))
        glyf += glyph_data(contours)
        loca.append(len(glyf))
    n = len(order)

    head = struct.pack(">IIIIHHqqhhhhHHhhh", 0x00010000, 0x00010000, 0, 0x5F0F3CF5, 0x000B, 1024,
                       0, 0, 0, -DESCENT, ADVANCE, ASCENT, 0, 8, 2, 1, 0)
    hhea = struct.pack(">IhhhHhhhhhhhhhhhH", 0x00010000, ASCENT, -DESCENT, 0, ADVANCE, 0, 0, ADVANCE,
                       1, 0, 0, 0, 0, 0, 0, 0, n)
    maxp = struct.pack(">IHHHHHHHHHHHHHH", 0x00010000, n, max_points, max_contours, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0)
    first, last = ord(chars[1]) if chars[0] == ' ' else ord(chars[0]), ord(chars[-1])
    os2 = struct.pack(">HhHHHhhhhhhhhhhh", 4, ADVANCE, 400, 5, 0, 512, 512, 0, 128, 512, 512, 0, 384, 64, 320, 0)
    os2 += bytes(10)                                    # PANOSE
    os2 += struct.pack(">IIII", 1 | 2, 0, 0, 0)          # Basic Latin + Latin-1.
    os2 += b"NONE"
    os2 += struct.pack(">HHHhhhHHII", 0x0040, 0x20, min(last, 0xFFFF), ASCENT, -DESCENT, 0, ASCENT, DESCENT, 1, 0)
    os2 += struct.pack(">hhHHH", 5 * PIXEL, 7 * PIXEL, 0, 32, 1)
    hmtx = b"".join(struct.pack(">Hh", ADVANCE, 0) for _ in range(n))

    # cmap format 4: one segment per character, plus the 0xFFFF terminator.
    codes = [ord(c) for c in chars]
    segs = codes + [0xFFFF]
    seg_x2 = len(segs) * 2
    search = 2 ** (len(segs).bit_length() - 1) * 2
    sub = struct.pack(">HHHHHHH", 4, 0, 0, seg_x2, search, (search // 2).bit_length() - 1, seg_x2 - search)
    sub += b"".join(struct.pack(">H", c) for c in segs) + b"\0\0"
    sub += b"".join(struct.pack(">H", c) for c in segs)
    sub += b"".join(struct.pack(">h", ((i + 1) - c) & 0xFFFF if c != 0xFFFF else 1) if False else
                    struct.pack(">H", ((i + 1) - c) & 0xFFFF if c != 0xFFFF else 1) for i, c in enumerate(segs))
    sub += b"".join(struct.pack(">H", 0) for _ in segs)
    sub = sub[:2] + struct.pack(">H", len(sub)) + sub[4:]
    cmap = struct.pack(">HHHHI", 0, 1, 3, 1, 12) + sub

    def name_record(name_id, text):
        return name_id, text.encode("utf-16-be")
    names = [name_record(0, "CC0 matnes"), name_record(1, "Matnes Pixel"), name_record(2, "Regular"),
             name_record(4, "Matnes Pixel Regular"), name_record(5, "Version 1.0"), name_record(6, "MatnesPixel-Regular")]
    storage, records = b"", b""
    for name_id, data in names:
        records += struct.pack(">HHHHHH", 3, 1, 0x409, name_id, len(data), len(storage))
        storage += data
    name = struct.pack(">HHH", 0, len(names), 6 + len(records)) + records + storage
    post = struct.pack(">IIhhIIIII", 0x00030000, 0, -PIXEL, PIXEL // 2, 1, 0, 0, 0, 0)
    loca_data = b"".join(struct.pack(">I", o) for o in loca)

    tables = {b"OS/2": os2, b"cmap": cmap, b"glyf": glyf, b"head": head, b"hhea": hhea, b"hmtx": hmtx,
              b"loca": loca_data, b"maxp": maxp, b"name": name, b"post": post}
    tags = sorted(tables)
    count = len(tags)
    entry = 2 ** (count.bit_length() - 1)
    font = struct.pack(">IHHHH", 0x00010000, count, entry * 16, entry.bit_length() - 1, count * 16 - entry * 16)
    offset = 12 + 16 * count
    directory, body = b"", b""
    for tag in tags:
        data = tables[tag]
        directory += struct.pack(">4sIII", tag, checksum(data), offset + len(body), len(data))
        body += data + b"\0" * ((4 - len(data) % 4) % 4)
    font += directory + body
    adjust = (0xB1B0AFBA - checksum(font)) & 0xFFFFFFFF
    head_at = offset + sum(len(tables[t]) + (4 - len(tables[t]) % 4) % 4 for t in tags[:tags.index(b"head")])
    font = font[:head_at + 8] + struct.pack(">I", adjust) + font[head_at + 12:]
    Path(path).write_bytes(font)
    print(f"{path}: {n} glyphs, {len(font)} bytes")


if __name__ == "__main__":
    build(sys.argv[1] if len(sys.argv) > 1 else "web/matnes-pixel.ttf")

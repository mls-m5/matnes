#!/usr/bin/env python3
# SPDX-License-Identifier: CC0-1.0
# Draws the web app icons (PWA manifest, home screen) in matnes's pixel style:
# a controller on the page's dark blue, drawn on a 32x32 grid and scaled up
# with hard pixel edges. Writes web/icons/icon-192.png, icon-512.png and
# icon-maskable-512.png (the maskable one keeps the drawing inside the safe
# circle). Standard library only.
#   python3 -I tools/make_web_icons.py [OUT_DIR]
import os
import struct
import sys
import zlib

BG = (0x0c, 0x0c, 0x18)
EDGE = (0x3c, 0x3c, 0x64)
BODY = (0xc8, 0xc8, 0xd8)
SHADE = (0x80, 0x80, 0x98)
DARK = (0x20, 0x20, 0x2c)
RED = (0xe0, 0x30, 0x30)
ACCENT = (0xfc, 0xbc, 0x3c)

# 32x32 drawing; '.' is the background.
ART = """
................................
................................
................................
................................
................................
................................
................................
................................
..eeeeeeeeeeeeeeeeeeeeeeeeeeee..
..ebbbbbbbbbbbbbbbbbbbbbbbbbbe..
..ebbbbbbbbbbbbbbbbbbbbbbbbbbe..
..ebbbbddbbbbbbbbbbbbbbbbbbbbe..
..ebbbbddbbbbbbbbbbbbbbbbbbbbe..
..ebbddddddbbbbbbbbbbbbbbbbbbe..
..ebbddddddbbaaaabbbrrbbbrrbbe..
..ebbbbddbbbbbbbbbbrrrrbrrrrbe..
..ebbbbddbbbbaaaabbrrrrbrrrrbe..
..ebbbbbbbbbbbbbbbbbrrbbbrrbbe..
..ebbbbbbbbbbbbbbbbbbbbbbbbbbe..
..esssssssssssssssssssssssssse..
..eeeeeeeeeeeeeeeeeeeeeeeeeeee..
................................
................................
................................
................................
................................
................................
................................
................................
................................
................................
................................
"""
COLOURS = {'.': BG, 'e': EDGE, 'b': BODY, 's': SHADE, 'd': DARK, 'r': RED, 'a': ACCENT}


def grid():
    rows = [r for r in ART.strip('\n').split('\n')]
    assert len(rows) == 32 and all(len(r) == 32 for r in rows), 'ART must be 32x32'
    return rows


def png(width, height, pixel):
    raw = b''.join(b'\0' + b''.join(bytes(pixel(x, y)) for x in range(width)) for y in range(height))

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def icon(size, inset):
    """The 32x32 drawing scaled to `size`, inside a margin of `inset` pixels."""
    rows = grid()
    span = size - 2 * inset

    def pixel(x, y):
        gx, gy = (x - inset) * 32 // span, (y - inset) * 32 // span
        if not (0 <= gx < 32 and 0 <= gy < 32):
            return BG
        return COLOURS[rows[gy][gx]]
    return png(size, size, pixel)


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), '..', 'web', 'icons')
    os.makedirs(out, exist_ok=True)
    for name, size, inset in (('icon-192.png', 192, 0), ('icon-512.png', 512, 0),
                              ('icon-maskable-512.png', 512, 64)):
        open(os.path.join(out, name), 'wb').write(icon(size, inset))
        print(os.path.join(out, name))


if __name__ == '__main__':
    main()

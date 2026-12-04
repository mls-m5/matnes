# SPDX-License-Identifier: CC0-1.0
# Tiles for the TROM test programs (original, CC0): a small 3x5 font in
# ASCII order (tile = character - $20) and, for the FME-7 test, CHR banks
# whose bytes name the bank. Run:
#   python3 -I examples/tests/tools/make_tiles.py examples/tests
import struct, sys, zlib

FONT = {  # 3x5 glyphs, '#' = ink
    ' ': ['...', '...', '...', '...', '...'], '!': ['.#.', '.#.', '.#.', '...', '.#.'],
    '$': ['.##', '##.', '.#.', '.##', '##.'], '-': ['...', '...', '###', '...', '...'],
    '.': ['...', '...', '...', '...', '.#.'], '/': ['..#', '..#', '.#.', '#..', '#..'],
    ':': ['...', '.#.', '...', '.#.', '...'], '=': ['...', '###', '...', '###', '...'],
    '0': ['###', '#.#', '#.#', '#.#', '###'], '1': ['.#.', '##.', '.#.', '.#.', '###'],
    '2': ['###', '..#', '###', '#..', '###'], '3': ['###', '..#', '.##', '..#', '###'],
    '4': ['#.#', '#.#', '###', '..#', '..#'], '5': ['###', '#..', '###', '..#', '###'],
    '6': ['###', '#..', '###', '#.#', '###'], '7': ['###', '..#', '.#.', '.#.', '.#.'],
    '8': ['###', '#.#', '###', '#.#', '###'], '9': ['###', '#.#', '###', '..#', '###'],
    'A': ['.#.', '#.#', '###', '#.#', '#.#'], 'B': ['##.', '#.#', '##.', '#.#', '##.'],
    'C': ['.##', '#..', '#..', '#..', '.##'], 'D': ['##.', '#.#', '#.#', '#.#', '##.'],
    'E': ['###', '#..', '##.', '#..', '###'], 'F': ['###', '#..', '##.', '#..', '#..'],
    'G': ['.##', '#..', '#.#', '#.#', '.##'], 'H': ['#.#', '#.#', '###', '#.#', '#.#'],
    'I': ['###', '.#.', '.#.', '.#.', '###'], 'J': ['..#', '..#', '..#', '#.#', '.#.'],
    'K': ['#.#', '#.#', '##.', '#.#', '#.#'], 'L': ['#..', '#..', '#..', '#..', '###'],
    'M': ['#.#', '###', '###', '#.#', '#.#'], 'N': ['##.', '#.#', '#.#', '#.#', '#.#'],
    'O': ['.#.', '#.#', '#.#', '#.#', '.#.'], 'P': ['##.', '#.#', '##.', '#..', '#..'],
    'Q': ['.#.', '#.#', '#.#', '##.', '.##'], 'R': ['##.', '#.#', '##.', '#.#', '#.#'],
    'S': ['.##', '#..', '.#.', '..#', '##.'], 'T': ['###', '.#.', '.#.', '.#.', '.#.'],
    'U': ['#.#', '#.#', '#.#', '#.#', '###'], 'V': ['#.#', '#.#', '#.#', '#.#', '.#.'],
    'W': ['#.#', '#.#', '###', '###', '#.#'], 'X': ['#.#', '#.#', '.#.', '#.#', '#.#'],
    'Y': ['#.#', '#.#', '.#.', '.#.', '.#.'], 'Z': ['###', '..#', '.#.', '#..', '###'],
}


def blank(height):
    return [[0] * 128 for _ in range(height)]


def put_font(pixels):
    for ch, rows in FONT.items():
        index = ord(ch) - 0x20
        x0, y0 = (index % 16) * 8, (index // 16) * 8
        for y, row in enumerate(rows):
            for x, c in enumerate(row):
                if c == '#':
                    pixels[y0 + 1 + y][x0 + 2 + x] = 3


def write_png(path, pixels):
    raw = bytearray()
    for row in pixels:
        raw.append(0)
        for x in range(0, 128, 4):
            raw.append((row[x] << 6) | (row[x + 1] << 4) | (row[x + 2] << 2) | row[x + 3])

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xffffffff)

    head = struct.pack('>IIBBBBB', 128, len(pixels), 2, 3, 0, 0, 0)
    palette = bytes([0, 0, 0, 0x50, 0x50, 0x50, 0xa0, 0xa0, 0xa0, 0xff, 0xff, 0xff])
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', head) + chunk(b'PLTE', palette) +
                          chunk(b'IDAT', zlib.compress(bytes(raw), 9)) + chunk(b'IEND', b''))


def write_chr(path, pixels):
    """NES 2bpp tiles in grid order (as matnes-png2chr writes them)."""
    data = bytearray()
    for row in range(len(pixels) // 8):
        for column in range(16):
            planes = [bytearray(8), bytearray(8)]
            for y in range(8):
                for x in range(8):
                    value = pixels[row * 8 + y][column * 8 + x]
                    for plane in range(2):
                        if value >> plane & 1:
                            planes[plane][y] |= 0x80 >> x
            data += planes[0] + planes[1]
    open(path, 'wb').write(bytes(data))


out = sys.argv[1]
font = blank(128)
put_font(font)
write_png(out + '/font.png', font)
write_chr(out + '/font.chr', font[:32])  # Tiles 0-63 (1 KiB) for `.incbin` in TROM CHR segments.

# FME-7 test CHR (128x256): table 0 = font (CHR banks 0-3); table 1 = banks
# 4-7 where every tile row's plane 0 equals the bank number and plane 1
# alternates rows, so each 1 KiB bank reads back its number and shows stripes.
fme7 = font + blank(128)
for bank in range(4, 8):
    for tile in range(64):
        x0, y0 = (tile % 16) * 8, 128 + (bank - 4) * 32 + (tile // 16) * 8
        for y in range(8):
            for x in range(8):
                fme7[y0 + y][x0 + x] = ((bank >> (7 - x)) & 1) | (((y + bank) & 1) << 1)
write_png(out + '/fme7_chr.png', fme7)

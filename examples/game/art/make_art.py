# Rostbit art generator.
# Copyright (c) Mattias Lasersköld. All rights reserved.
#
# Draws the game's own placeholder pixel art as one indexed 128x256 PNG
# (palette indices 0-3): rows 0-127 are pattern table 0 (background: font and
# mine metatiles), rows 128-255 pattern table 1 (sprites: Bitt). Run:
#   python3 -I examples/game/art/make_art.py examples/game/art/rostbit.png
# The PNG is committed; the build converts it with matnes-png2chr. Replace it
# with hand-drawn art at any time (keep 8x8 cells and four indices).
import struct
import sys
import zlib

W, H = 128, 256
pixels = [[0] * W for _ in range(H)]


def tile_origin(table, index):
    return (index % 16) * 8, table * 128 + (index // 16) * 8


def put_tile(table, index, rows):
    """rows: 8 strings of '.0123' / 'abc' chars."""
    x0, y0 = tile_origin(table, index)
    for y, row in enumerate(rows):
        for x, ch in enumerate(row):
            pixels[y0 + y][x0 + x] = '.abc'.index(ch) if ch in '.abc' else int(ch)


def put_block(table, first, rows, columns):
    """Place a (columns*8)-wide picture as consecutive tiles row by row:
    tile order is column-major per 8-pixel row band (first, first+1, ...)."""
    tiles = []
    for band in range(len(rows) // 8):
        for col in range(columns):
            tiles.append([r[col * 8:(col + 1) * 8] for r in rows[band * 8:(band + 1) * 8]])
    for i, t in enumerate(tiles):
        put_tile(table, first + i, t)


# --- Font: 5x7 glyphs in 8x8 cells, tile index = ASCII - $20 -------------
GLYPHS = {
    ' ': ['.....'] * 7,
    '!': ['..c..', '..c..', '..c..', '..c..', '..c..', '.....', '..c..'],
    '(': ['...c.', '..c..', '.c...', '.c...', '.c...', '..c..', '...c.'],
    ')': ['.c...', '..c..', '...c.', '...c.', '...c.', '..c..', '.c...'],
    ',': ['.....', '.....', '.....', '.....', '..c..', '..c..', '.c...'],
    '-': ['.....', '.....', '.....', 'ccccc', '.....', '.....', '.....'],
    '.': ['.....', '.....', '.....', '.....', '.....', '.cc..', '.cc..'],
    ':': ['.....', '.cc..', '.cc..', '.....', '.cc..', '.cc..', '.....'],
    '?': ['.ccc.', 'c...c', '....c', '...c.', '..c..', '.....', '..c..'],
    '0': ['.ccc.', 'c...c', 'c..cc', 'c.c.c', 'cc..c', 'c...c', '.ccc.'],
    '1': ['..c..', '.cc..', '..c..', '..c..', '..c..', '..c..', '.ccc.'],
    '2': ['.ccc.', 'c...c', '....c', '..cc.', '.c...', 'c....', 'ccccc'],
    '3': ['cccc.', '....c', '....c', '.ccc.', '....c', '....c', 'cccc.'],
    '4': ['...c.', '..cc.', '.c.c.', 'c..c.', 'ccccc', '...c.', '...c.'],
    '5': ['ccccc', 'c....', 'cccc.', '....c', '....c', 'c...c', '.ccc.'],
    '6': ['..cc.', '.c...', 'c....', 'cccc.', 'c...c', 'c...c', '.ccc.'],
    '7': ['ccccc', '....c', '...c.', '..c..', '.c...', '.c...', '.c...'],
    '8': ['.ccc.', 'c...c', 'c...c', '.ccc.', 'c...c', 'c...c', '.ccc.'],
    '9': ['.ccc.', 'c...c', 'c...c', '.cccc', '....c', '...c.', '.cc..'],
    'A': ['.ccc.', 'c...c', 'c...c', 'ccccc', 'c...c', 'c...c', 'c...c'],
    'B': ['cccc.', 'c...c', 'c...c', 'cccc.', 'c...c', 'c...c', 'cccc.'],
    'C': ['.ccc.', 'c...c', 'c....', 'c....', 'c....', 'c...c', '.ccc.'],
    'D': ['ccc..', 'c..c.', 'c...c', 'c...c', 'c...c', 'c..c.', 'ccc..'],
    'E': ['ccccc', 'c....', 'c....', 'cccc.', 'c....', 'c....', 'ccccc'],
    'F': ['ccccc', 'c....', 'c....', 'cccc.', 'c....', 'c....', 'c....'],
    'G': ['.ccc.', 'c...c', 'c....', 'c.ccc', 'c...c', 'c...c', '.cccc'],
    'H': ['c...c', 'c...c', 'c...c', 'ccccc', 'c...c', 'c...c', 'c...c'],
    'I': ['.ccc.', '..c..', '..c..', '..c..', '..c..', '..c..', '.ccc.'],
    'J': ['..ccc', '...c.', '...c.', '...c.', '...c.', 'c..c.', '.cc..'],
    'K': ['c...c', 'c..c.', 'c.c..', 'cc...', 'c.c..', 'c..c.', 'c...c'],
    'L': ['c....', 'c....', 'c....', 'c....', 'c....', 'c....', 'ccccc'],
    'M': ['c...c', 'cc.cc', 'c.c.c', 'c.c.c', 'c...c', 'c...c', 'c...c'],
    'N': ['c...c', 'c...c', 'cc..c', 'c.c.c', 'c..cc', 'c...c', 'c...c'],
    'O': ['.ccc.', 'c...c', 'c...c', 'c...c', 'c...c', 'c...c', '.ccc.'],
    'P': ['cccc.', 'c...c', 'c...c', 'cccc.', 'c....', 'c....', 'c....'],
    'Q': ['.ccc.', 'c...c', 'c...c', 'c...c', 'c.c.c', 'c..c.', '.cc.c'],
    'R': ['cccc.', 'c...c', 'c...c', 'cccc.', 'c.c..', 'c..c.', 'c...c'],
    'S': ['.cccc', 'c....', 'c....', '.ccc.', '....c', '....c', 'cccc.'],
    'T': ['ccccc', '..c..', '..c..', '..c..', '..c..', '..c..', '..c..'],
    'U': ['c...c', 'c...c', 'c...c', 'c...c', 'c...c', 'c...c', '.ccc.'],
    'V': ['c...c', 'c...c', 'c...c', 'c...c', 'c...c', '.c.c.', '..c..'],
    'W': ['c...c', 'c...c', 'c...c', 'c.c.c', 'c.c.c', 'c.c.c', '.c.c.'],
    'X': ['c...c', 'c...c', '.c.c.', '..c..', '.c.c.', 'c...c', 'c...c'],
    'Y': ['c...c', 'c...c', '.c.c.', '..c..', '..c..', '..c..', '..c..'],
    'Z': ['ccccc', '....c', '...c.', '..c..', '.c...', 'c....', 'ccccc'],
}
for ch, rows in GLYPHS.items():
    cell = ['.' + r + '..' for r in rows] + ['........']
    put_tile(0, ord(ch) - 0x20, cell)
# Capital O with dots (Ö), drawn for '[': a full-height O (rows 1-7) with the
# dots above it on row 0.
put_tile(0, ord('[') - 0x20, ['..c.c...', '..ccc...', '.c...c..', '.c...c..', '.c...c..', '.c...c..', '.c...c..', '..ccc...'])


# --- Mine metatiles: 16x16, stored as tiles TL, TR, BL, BR ----------------
def noise(x, y, seed):
    v = (x * 73 + y * 151 + seed * 199) ^ (x * y * 31 + seed)
    v = (v * 1103515245 + 12345) & 0x7fffffff
    return v >> 16


def metatile(first, draw):
    rows = [''.join(draw(x, y) for x in range(16)) for y in range(16)]
    put_tile(0, first + 0, [r[0:8] for r in rows[0:8]])
    put_tile(0, first + 1, [r[8:16] for r in rows[0:8]])
    put_tile(0, first + 2, [r[0:8] for r in rows[8:16]])
    put_tile(0, first + 3, [r[8:16] for r in rows[8:16]])


def rock(x, y, seed=1):
    edge = x == 0 or y == 0 or x == 15 or y == 15
    n = noise(x // 2, y // 2, seed) % 7
    if edge and noise(x, y, seed + 5) % 3 == 0:
        return '.'
    return 'a' if n < 3 else ('b' if n < 6 else 'c')


def moss_rock(x, y):
    if y < 3 or (y < 6 and noise(x, 0, 9) % 5 > y - 2):
        return 'c' if (x + y) % 3 == 0 else 'b'
    return 'a' if noise(x // 2, y // 2, 3) % 5 else '.'


def metal(x, y):
    if x in (0, 15) or y in (0, 15):
        return 'a'
    if (x, y) in ((2, 2), (13, 2), (2, 13), (13, 13)):
        return 'c'
    return 'b' if (x + y) % 8 else 'c'


def crate(x, y):
    if x in (0, 15) or y in (0, 15):
        return 'a'
    if x == y or x == 15 - y:
        return 'c'
    return 'b' if y % 5 else 'a'


def lamp(x, y):
    if 6 <= x <= 9 and y <= 3:
        return 'a'
    dx, dy = x - 7.5, y - 8
    d = dx * dx + dy * dy
    if d < 6:
        return 'c'
    if d < 14:
        return 'b'
    if d < 22 and (x + y) % 2 == 0:
        return 'a'
    return '.'


def plank(x, y):
    if y >= 7:
        return '.' if not (x in (2, 13) and y < 12) else 'a'
    if y in (0, 6):
        return 'a'
    return 'c' if x % 5 == 0 else 'b'


def wall(x, y):
    return 'a' if noise(x, y, 7) % 23 == 0 else '.'


metatile(0x40, rock)
metatile(0x44, moss_rock)
metatile(0x48, metal)
metatile(0x4c, crate)
metatile(0x50, lamp)
metatile(0x54, plank)
metatile(0x58, wall)


def magnet_plate(x, y):
    if y == 0 or x in (0, 15):
        return 'a'
    if y >= 14:
        return 'c'                          # Bright underside: Bitt sticks here.
    if y in (4, 9):
        return 'a'
    if 5 <= y <= 8 and (x + y) % 4 == 0:
        return 'c'                          # Field lines.
    return 'b'


def gate(x, y):
    if x in (0, 1, 14, 15):
        return 'a' if y % 4 else 'b'        # Frame with bolts.
    if x in (5, 10):
        return 'a'                          # Bars.
    return 'c' if (x + y // 2) % 5 == 0 else ('b' if (y + x) % 3 else '.')


metatile(0x5c, magnet_plate)
metatile(0x60, gate)

# --- Bitt, 16x24 in 2x3 sprite tiles: frames stand, run, jump --------------
HEAD = [
    '......cc........',
    '.....cccc.......',
    '....aaaaaaa.....',
    '...abbbbbbba....',
    '...abaaaaaba....',
    '...abacacaba....',
    '...abaaaaaba....',
    '...abbbbbbba....',
    '....aaaaaaa.....',
    '.....aaaaa......',
    '...aabbbbbaa....',
    '..abbbbbbbbba...',
    '..abbaaaaabba...',
    '..abbabbbabbaaa.',
    '..abbaaaaabbacc.',
    '..abbbbbbbbbaa..',
    '...abbbbbbba....',
    '....aaaaaaa.....',
]
LEGS = {
    'stand': ['....aa...aa.....', '...abba.abba....', '...abba.abba....',
              '..aaaaa.aaaaa...', '..abbba.abbba...', '..aaaaa.aaaaa...'],
    'run': ['....aa..aa......', '...abba..abba...', '..abba....abba..',
            '.aaaaa....aaaaa.', '.abbba....abbba.', '.aaaaa....aaaaa.'],
    'jump': ['...aaa.aaa......', '..abba.abba.....', '..aaaa.aaaa.....',
             '................', '................', '................'],
}
for frame, first in (('stand', 0x00), ('run', 0x06), ('jump', 0x0c)):
    put_block(1, first, HEAD + LEGS[frame], 2)


# --- SPEL2 sprites (pattern table 1) ----------------------------------------
def sprite16(first, rows):
    put_block(1, first, rows, 2)


put_tile(1, 0x12, ['........', '...c....', '..cbc...', '.cbbbc..', '..cbc...', '...c....', '........', '........'])  # Spark.
put_tile(1, 0x13, ['..c..c..', '.cbccbc.', 'cbbbbbbc', '.cbbbbc.', '.cbbbbc.', 'cbbbbbbc', '.cbccbc.', '..c..c..'])  # Charged.
CRAWLER_A = ['................', '................', '................', '................',
          '.....aaaaaa.....', '...aabbbbbbaa...', '..abbbbbbbbbba..', '.abbcbbbbbcbbba.',
          '.abbbbbbbbbbbba.', '.abbbbbbbbbbbba.', '..aaaaaaaaaaaa..', '..a.a.a..a.a.a..',
          '.a..a..a..a..a..', '................', '................', '................']
CRAWLER_B = CRAWLER_A[:11] + ['...a.a.aa.a.a...', '...a.a.aa.a.a...', '................', '................', '................']
sprite16(0x18, CRAWLER_A)
sprite16(0x1c, CRAWLER_B)
HOPPER_SIT = ['................', '................', '................', '................',
            '................', '......aaaa......', '....aabbbbaa....', '...abbcbbcbba...',
            '..abbbbbbbbbba..', '..abbbbaabbbba..', '..abbbbbbbbbba..', '...abbbbbbbba...',
            '....aaaaaaaa....', '...aa......aa...', '..aa........aa..', '................']
HOPPER_JUMP = ['................', '......aaaa......', '....aabbbbaa....', '...abbcbbcbba...',
             '..abbbbbbbbbba..', '..abbbbaabbbba..', '..abbbbbbbbbba..', '...abbbbbbbba...',
             '....aaaaaaaa....', '.....a....a.....', '.....a....a.....', '....aa....aa....',
             '................', '................', '................', '................']
sprite16(0x20, HOPPER_SIT)
sprite16(0x24, HOPPER_JUMP)
FLYER_A = ['................', '.aaa........aaa.', 'abbba......abbba', 'abbbbaaaaaabbbba',
          '.abbbbbbbbbbbba.', '..abbbcbbcbbba..', '...abbbbbbbba...', '....abbbbbba....',
          '.....aabbaa.....', '.......cc.......', '................', '................',
          '................', '................', '................', '................']
FLYER_B = ['................', '................', '................', '....aaaaaaaa....',
          '...abbbbbbbba...', '.aabbbcbbcbbbaa.', 'abbbbbbbbbbbbbba', 'abba.abbbba.abba',
          '.aa..aabbaa..aa.', '.......cc.......', '................', '................',
          '................', '................', '................', '................']
sprite16(0x28, FLYER_A)
sprite16(0x2c, FLYER_B)
TURRET = ['.......aa.......', '.......cc.......', '.....aaaaaa.....', '....abbbbbba....',
        '..aabbccccbbaa..', 'aacbbcaaaacbbcaa', 'aacbbcaaaacbbcaa', '..aabbccccbbaa..',
        '....abbbbbba....', '....abbbbbba....', '...aabbbbbbaa...', '...abbbbbbbba...',
        '..abbbbbbbbbba..', '..aaaaaaaaaaaa..', '................', '................']
sprite16(0x30, TURRET)
put_tile(1, 0x34, ['........', '..aaa...', '.abcba..', '.acccа..'.replace('а', 'a'), '.abcba..', '..aaa...', '........', '........'])  # Bullet.
put_tile(1, 0x35, ['........', '..aaa...', '.abbba..', '.ab.ba..', '.abbba..', '..aaa...', '........', '........'])  # Bolt.
put_tile(1, 0x36, ['...aa...', '.aaaaaa.', '.abbbba.', '.abccba.', '.abccba.', '.abbbba.', '.aaaaaa.', '........'])  # Battery.
put_tile(1, 0x37, ['...aa...', '..abba..', '.abccba.', '.acccca.', '.abccba.', '..abba..', '...aa...', '...aa...'])  # Lamp top.
put_tile(1, 0x38, ['...aa...', '...aa...', '...aa...', '..aaaa..', '..abba..', '.aaaaaa.', '........', '........'])  # Lamp post.
put_tile(1, 0x40, ['........', '.cc.cc..', '.cc.cc..', '.cc.cc..', '.cc.cc..', '.cc.cc..', '........', '........'])  # 2 pips.
put_tile(1, 0x41, ['........', '.cc.aa..', '.cc.aa..', '.cc.aa..', '.cc.aa..', '.cc.aa..', '........', '........'])  # 1 pip.
put_tile(1, 0x42, ['........', '.aa.aa..', '.aa.aa..', '.aa.aa..', '.aa.aa..', '.aa.aa..', '........', '........'])  # 0 pips.
# Moving platform: left end, middle, right end ($14-$16).
put_tile(1, 0x14, ['aaaaaaaa', 'abbbbbbb', 'abcbbcbb', 'abbbbbbb', 'aaaaaaaa', '.a......', '.a......', '........'])
put_tile(1, 0x15, ['aaaaaaaa', 'bbbbbbbb', 'bcbbcbbc', 'bbbbbbbb', 'aaaaaaaa', '........', '........', '........'])
put_tile(1, 0x16, ['aaaaaaaa', 'bbbbbbba', 'bbcbbcba', 'bbbbbbba', 'aaaaaaaa', '......a.', '......a.', '........'])
# Magnet boots item ($39): a horseshoe magnet.
put_tile(1, 0x39, ['........', '.cc..cc.', '.bb..bb.', '.aa..aa.', '.aa..aa.', '.aaaaaa.', '..aaaa..', '........'])
# Falling rock, 16x16 ($44-$47).
ROCK = []
for y in range(16):
    row = ''
    for x in range(16):
        dx, dy = (x - 7.5) / 7.2, (y - 8.5) / 6.6
        d = dx * dx + dy * dy
        if d > 1:
            row += '.'
        elif d > 0.72:
            row += 'a'
        else:
            row += 'c' if noise(x // 2, y // 2, 11) % 5 == 0 else 'b'
    ROCK.append(row)
sprite16(0x44, ROCK)


# The Drill, the boss: 32x32 drilling machine facing left, two frames for the
# turning drill ($60-$6F and $70-$7F, 4x4 tiles row by row).
def borren(phase):
    rows = []
    for y in range(32):
        row = ''
        for x in range(32):
            ch = '.'
            if 26 <= x <= 28 and 1 <= y <= 5:             # Exhaust pipe.
                ch = 'a' if x in (26, 28) or y == 1 else 'b'
            if 12 <= x <= 30 and 5 <= y <= 23:            # Body.
                edge = x in (12, 30) or y in (5, 23)
                ch = 'a' if edge else 'b'
                if 20 <= x <= 27 and 8 <= y <= 12:        # Cab window.
                    ch = 'a' if x in (20, 27) or y in (8, 12) else 'c'
                if y in (15, 19) and 14 <= x <= 28 and x % 3 == 0:
                    ch = 'a'                              # Rivets.
            half = x * 7 / 11                             # Drill cone, tip left.
            if x <= 11 and abs(y - 14.5) <= half + 0.5:
                stripe = (x - abs(int(y - 14.5)) + phase * 2) // 2 % 2
                ch = 'a' if abs(y - 14.5) > half - 0.6 else ('c' if stripe else 'b')
            if 11 <= x <= 12 and 9 <= y <= 20:            # Collar.
                ch = 'a' 
            if 8 <= x <= 31 and 24 <= y <= 31:            # Treads.
                ch = 'a' if y in (24, 31) or x in (8, 31) else 'b'
                for cx in (12, 19, 26):
                    if (x - cx) ** 2 + (y - 27.5) ** 2 < 6:
                        ch = 'c' if (x - cx) ** 2 + (y - 27.5) ** 2 < 2 else 'a'
            row += ch
        rows.append(row)
    return rows


put_block(1, 0x60, borren(0), 4)
put_block(1, 0x70, borren(1), 4)


# The Core, the last boss: a 32x32 sphere, shutters closed ($80-$8F) or the
# eye open ($90-$9F), 4x4 tiles row by row.
def core(open_eye):
    rows = []
    for y in range(32):
        row = ''
        for x in range(32):
            dx, dy = x - 15.5, y - 15.5
            d = (dx * dx + dy * dy) ** 0.5
            ch = '.'
            if d < 15:
                ch = 'a' if d > 13.5 else 'b'
                if open_eye:
                    if d < 9:
                        ch = 'c' if d < 4 or (5.5 < d < 7) else 'a'
                    if d < 2:
                        ch = 'a'                      # Pupil.
                else:
                    if d < 12 and int(y) % 6 in (0, 1):
                        ch = 'a'                      # Shutter seams.
                    if d < 12 and int(y) % 6 == 2:
                        ch = 'c'                      # Shine on each shutter.
            if x in (15, 16) and y < 3:
                ch = 'a'                              # Cable stub on top.
            row += ch
        rows.append(row)
    return rows


put_block(1, 0x80, core(False), 4)
put_block(1, 0x90, core(True), 4)


# Explosion, six frames ($A0-$C8): a small white core (8x8), a fast burst
# (16x16, 24x24), then the middle goes dark first while the ring fades and
# sparks fly out (24x24). Frames 0-1 use the grey palette (white), the rest
# the warm one (yellow 'c', orange 'b', red 'a').
def boom(size, frame):
    half = size / 2
    rows = []
    for y in range(size):
        row = ''
        for x in range(size):
            dx, dy = x + 0.5 - half, y + 0.5 - half
            r = (dx * dx + dy * dy) ** 0.5
            n = noise(x, y, 40 + frame) % 7
            ch = '.'
            if frame == 0:
                ch = 'c' if r < 2.2 else ('b' if r < 3.4 else '.')
            elif frame == 1:
                ch = 'c' if r < 4 else ('b' if r < 6.5 else ('a' if r < 7.6 and n < 4 else '.'))
            elif frame == 2:
                ch = 'c' if r < 5 else ('b' if r < 8.5 else ('a' if r < 11 and n < 5 else '.'))
            elif frame == 3:                                    # Hollow centre.
                if 4 < r < 7:
                    ch = 'c'
                elif 7 <= r < 9.5:
                    ch = 'b'
                elif 9.5 <= r < 11.5 and n < 4:
                    ch = 'a'
            elif frame == 4:
                if 7.5 < r < 10:
                    ch = 'b' if n < 3 else ('a' if n < 5 else '.')
                elif 10.5 < r < 12 and n == 0:
                    ch = 'c'                                    # Sparks.
            else:
                if 9 < r < 12 and n == 0:
                    ch = 'a' if (x + y) % 3 else 'b'
            row += ch
        rows.append(row)
    return rows


put_tile(1, 0xa0, boom(8, 0))
put_block(1, 0xa1, boom(16, 1), 2)
for frame, first in ((2, 0xa5), (3, 0xae), (4, 0xb7), (5, 0xc0)):
    put_block(1, first, boom(24, frame), 3)

for i in range(26):  # Sprite letters A-Z ($D0-$E9) for the password screen.
    ch = chr(ord('A') + i)
    put_tile(1, 0xd0 + i, ['.' + r + '..' for r in GLYPHS[ch]] + ['........'])
for i, ch in enumerate('PAUSE'):  # Pause text as sprites ($5A-$5E).
    put_tile(1, 0x5a + i, ['.' + r + '..' for r in GLYPHS[ch]] + ['........'])
for digit in range(10):
    rows = GLYPHS[str(digit)]
    put_tile(1, 0x50 + digit, ['.' + r + '..' for r in rows] + ['........'])

# --- Write the indexed PNG ---------------------------------------------------
def chunk(kind, data):
    body = kind + data
    return struct.pack('>I', len(data)) + body + struct.pack('>I', zlib.crc32(body) & 0xffffffff)


raw = bytearray()
for row in pixels:
    raw.append(0)
    for x in range(0, W, 4):
        raw.append((row[x] << 6) | (row[x + 1] << 4) | (row[x + 2] << 2) | row[x + 3])
# Preview palette only (the NES palette comes from the game's palette bytes).
palette = bytes([0, 0, 0, 0x60, 0x60, 0x60, 0xc0, 0x60, 0x20, 0xf0, 0xf0, 0xc0])
png = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 2, 3, 0, 0, 0)) +
       chunk(b'PLTE', palette) + chunk(b'IDAT', zlib.compress(bytes(raw), 9)) + chunk(b'IEND', b''))
open(sys.argv[1], 'wb').write(png)

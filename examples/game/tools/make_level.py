# Rostbit level generator.
# Copyright (c) Mattias Lasersköld. All rights reserved.
#
# Builds the levels as ASCII maps and writes examples/game/levels.inc: per
# level 16 bytes per metatile column (rows 0-14 top to bottom, then padding),
# a spawn list and an entry in level_table:
#   python3 -I examples/game/tools/make_level.py examples/game/levels.inc
import sys

ROWS = 15
# Map characters -> metatile ids (see mt_tiles in src/level.asm).
IDS = {'.': 0, '#': 1, 'M': 3, 'B': 4, 'L': 5, '-': 6, ',': 7, '=': 8, 'D': 9}
# Actors, placed as (column, row, kind). Enemies and items stand in the cell
# above the floor; flyers and floating items anywhere in the air.
#   c Crawler  h Hopper  f Flyer  t Turret  o bolt  e battery  b magnet boots
#   l checkpoint lamp (stands on the floor; Bitt restarts beside it)
#   p moving platform (32x8, top at the row's top, sways 32 px right and back,
#     all in step: gaps between them stay constant). Neighbours sit on
#     different rows, so at most 8 platform sprites share a line.
KINDS = {'c': 1, 'h': 2, 'f': 3, 't': 4, 'o': 6, 'e': 7, 'l': 8, 'p': 10, 'b': 11}


class Level:
    def __init__(self, name, cols):
        self.name = name
        self.cols = cols
        self.grid = [['.'] * cols for _ in range(ROWS)]
        self.spawns = []
        self.boss = 0                                    # 1 The Drill, 2 the Core.
        self.exit_col = 0
        self.palette = None
        self.mode = 0                                    # 1: the collapse (autoscroll).

    def fill(self, c0, c1, r0, r1, ch):
        for c in range(c0, c1 + 1):
            for r in range(r0, r1 + 1):
                self.grid[r][c] = ch

    def frame(self):
        self.fill(0, self.cols - 1, 0, 0, '#')               # Ceiling.
        self.fill(0, 1, 0, 14, '#')                          # Left wall.
        self.fill(self.cols - 2, self.cols - 1, 0, 14, '#')  # Right wall.

    def decorate(self, lamps):
        for c, r in lamps:
            self.grid[r][c] = 'L'                             # Wall lamps (decor).
        for r in range(2, 11):                                # Sparse wall texture.
            for c in range(self.cols):
                if self.grid[r][c] == '.' and (c * 7 + r * 13) % 19 == 0:
                    self.grid[r][c] = ','

    def metatile(self, r, c):
        ch = self.grid[r][c]
        if ch == '#' and r > 0 and self.grid[r - 1][c] in '.,LD':
            return 2                                          # Moss on exposed rock tops.
        return IDS[ch]


# --- Level 1: The Shaft ------------------------------------------------------
one = Level('The Shaft', 176)
BOSS_COL = 160                          # Boss room: columns 160-173 (one screen).
one.frame()
one.fill(2, 19, 12, 14, '#')            # Start floor, then a 2-column pit.
one.fill(22, 35, 12, 14, '#')
one.fill(27, 30, 9, 9, '-')             # Plank platform.
one.fill(36, 55, 10, 14, '#')           # Raised floor, ledge at column 55.
one.fill(56, 60, 12, 14, '#')           # Step down: coyote-time test.
one.fill(64, 90, 12, 14, '#')
one.fill(70, 70, 10, 11, 'B')           # Crate obstacle, 32 px.
one.fill(82, 86, 8, 8, 'M')             # Metal platforms.
one.fill(94, 121, 12, 14, '#')
for i, c in enumerate(range(100, 105)):  # Staircase.
    one.fill(c, c, 11 - i, 11, '#')
one.fill(105, 108, 7, 11, '#')
# 122-137: a wide pit crossed on three moving platforms.
one.fill(138, 143, 12, 14, '#')
one.fill(144, 145, 10, 14, '#')         # Step up to the last ledge.
one.fill(146, BOSS_COL - 1, 8, 14, '#')  # Ledge; its face is the boss room's wall.
one.fill(BOSS_COL, one.cols - 3, 12, 14, '#')  # Boss room floor, 64 px below the ledge.
one.decorate(((5, 6), (24, 5), (45, 5), (66, 6), (88, 5), (112, 6), (135, 4),
              (150, 3), (164, 4), (170, 4)))
one.spawns = [
    (8, 10, 'o'), (10, 10, 'o'), (12, 10, 'o'),
    (16, 11, 'c'),
    (28, 8, 'o'), (29, 8, 'o'), (31, 11, 'c'),
    (34, 11, 'h'),
    (45, 9, 'c'), (50, 5, 'f'), (53, 9, 'o'),
    (58, 11, 'e'), (62, 9, 'o'),
    (66, 11, 'l'),
    (75, 11, 'h'), (84, 7, 't'), (88, 11, 'c'), (92, 8, 'o'),
    (97, 6, 'f'),
    (106, 6, 't'), (110, 11, 'e'), (114, 11, 'l'),
    (116, 5, 'f'), (118, 11, 'c'),
    (123, 10, 'p'), (126, 7, 'o'), (128, 9, 'p'), (131, 7, 'o'), (133, 10, 'p'),
    (141, 11, 'h'), (145, 9, 't'),
    (149, 7, 'l'), (152, 6, 'o'), (154, 6, 'o'), (156, 7, 'e'),
]
one.boss = 1
one.palette = 'palette_shaft'

# --- Level 2: The Magnet Halls -----------------------------------------------
# Blue magnet plates ('=') line the ceiling over pits and a wall: with the
# magnet boots, hold A under a plate to stick to it and walk on the ceiling
# until the plate ends or A is released. The level ends at the Core's gate.
two = Level('The Magnet Halls', 160)
two.frame()
two.fill(2, 21, 12, 14, '#')            # Start floor; the boots wait here.
two.fill(18, 41, 1, 6, '#')             # Rock above the first plate ...
two.fill(18, 41, 7, 7, '=')             # ... over the first pit (22-37).
two.fill(38, 61, 12, 14, '#')           # Floor with a Crawler and a checkpoint.
two.fill(62, 92, 1, 6, '#')
two.fill(62, 92, 7, 7, '=')             # Two plates over the long pit (64-87),
two.fill(75, 76, 7, 7, '#')             # a gap between them: drop onto ...
two.fill(75, 76, 10, 14, '#')           # ... the pillar, then jump up again.
two.fill(88, 113, 12, 14, '#')
two.fill(102, 103, 10, 11, '#')         # A step before the wall.
two.fill(110, 113, 8, 11, '#')          # The wall: 64 px, too high to jump.
two.fill(100, 122, 1, 4, '#')
two.fill(100, 122, 5, 5, '=')           # A plate over the wall.
two.fill(114, 157, 12, 14, '#')
two.fill(150, 151, 9, 11, 'D')          # The Core's gate: the level's exit.
two.decorate(((6, 6), (30, 9), (50, 5), (80, 9), (96, 7), (128, 4), (140, 5)))
two.spawns = [
    (8, 11, 'b'), (12, 10, 'o'), (14, 10, 'o'),
    (26, 8, 'o'), (30, 8, 'o'), (34, 8, 'o'),
    (46, 11, 'c'), (52, 11, 'l'), (57, 6, 'f'),
    (68, 8, 'o'), (72, 8, 'o'), (75, 9, 'e'), (82, 8, 'o'), (86, 8, 'o'),
    (95, 11, 'l'), (98, 11, 'h'), (106, 11, 'c'), (108, 7, 'o'), (117, 11, 't'),
    (118, 7, 'o'), (124, 11, 'c'), (130, 11, 'l'), (136, 11, 'h'), (142, 6, 'f'),
]
two.exit_col = 150
two.palette = 'palette_halls'

# --- Level 3: The Core --------------------------------------------------------
# Red-hot rock near the Core: a ceiling walk, a turret, the swaying platforms
# again, a last ledge and the Core's chamber. The Core floats high up on the
# right; its eye can only be shot from the magnet plate in the chamber's
# ceiling, reached from a block on the floor.
three = Level('The Core', 112)
CORE_COL = 96                           # Core chamber: columns 96-109.
three.frame()
three.fill(2, 19, 12, 14, '#')
three.fill(18, 29, 1, 6, '#')
three.fill(18, 29, 7, 7, '=')           # Ceiling walk over the first pit (20-27).
three.fill(28, 45, 12, 14, '#')
three.fill(62, 77, 12, 14, '#')         # 46-61: the pit with three platforms.
three.fill(78, 79, 10, 14, '#')         # Step up to the last ledge.
three.fill(80, CORE_COL - 1, 8, 14, '#')  # Ledge; its face is the chamber's wall.
three.fill(CORE_COL, three.cols - 3, 12, 14, '#')  # Chamber floor.
three.fill(99, 100, 10, 11, '#')        # Block to jump up to the plate from.
three.fill(97, 106, 1, 4, '#')
three.fill(97, 106, 5, 5, '=')          # Plate in the chamber's ceiling.
three.decorate(((6, 6), (34, 5), (54, 4), (70, 6), (86, 3), (98, 8), (104, 8)))
three.spawns = [
    (8, 10, 'o'), (10, 10, 'o'), (12, 11, 'c'),
    (22, 8, 'o'), (25, 8, 'o'),
    (30, 11, 'l'), (36, 11, 'h'), (44, 11, 't'),
    (47, 10, 'p'), (50, 7, 'o'), (52, 9, 'p'), (55, 7, 'o'), (57, 10, 'p'),
    (64, 11, 'l'), (68, 5, 'f'), (72, 11, 'e'), (74, 11, 'c'),
    (84, 7, 'l'), (88, 6, 'o'), (90, 7, 'e'), (92, 6, 'o'),
]
three.boss = 2
three.palette = 'palette_core'

# --- Level 4: The Collapse ----------------------------------------------------
# With the Core switched off the mine caves in. The camera scrolls on by itself
# (collapse.asm): Bitt is crushed if the left edge of the screen catches him,
# and rocks keep falling ahead of him. Everything learnt so far, in a hurry,
# up to the lift at the end.
four = Level('The Collapse', 152)
four.frame()
four.fill(2, 20, 12, 14, '#')
four.fill(24, 41, 12, 14, '#')          # 21-23: a short pit.
four.fill(45, 59, 12, 14, '#')          # 42-44: a wider pit.
four.fill(50, 51, 10, 11, '#')          # A step.
four.fill(58, 76, 1, 6, '#')
four.fill(58, 76, 7, 7, '=')            # Magnet plate over the pit 60-75.
four.fill(76, 96, 12, 14, '#')
four.fill(100, 115, 12, 14, '#')        # 97-99: a pit.
four.fill(106, 106, 10, 11, 'B')        # Crates.
four.fill(118, 122, 10, 10, '-')        # 116-125: a pit with a plank.
four.fill(126, four.cols - 3, 12, 14, '#')
four.fill(146, 147, 9, 11, 'D')         # The lift to the surface: the exit.
four.decorate(((8, 5), (30, 6), (48, 4), (82, 5), (104, 6), (130, 4), (140, 5)))
four.spawns = [
    (10, 10, 'o'), (14, 10, 'o'),
    (32, 11, 'c'), (36, 10, 'o'),
    (54, 11, 'c'),
    (64, 8, 'o'), (68, 8, 'o'), (72, 8, 'o'),
    (80, 11, 'l'), (84, 11, 'e'), (88, 11, 'h'), (92, 5, 'f'),
    (110, 11, 'c'), (112, 10, 'o'), (120, 9, 'o'),
    (128, 11, 'l'), (132, 11, 'e'), (136, 11, 'c'), (142, 6, 'f'),
]
four.exit_col = 146
four.palette = 'palette_collapse'
four.mode = 1

LEVELS = [one, two, three, four]

lines = ['; Generated by examples/game/tools/make_level.py; do not edit by hand.',
         '; Copyright (c) Mattias Lasersköld. All rights reserved.',
         '; 16 bytes per metatile column: rows 0-14 top to bottom, then padding.',
         'LEVEL_COUNT = %d' % len(LEVELS),
         'LEVEL1_COLUMNS = %d' % one.cols,
         'BOSS_COLUMN = %d' % BOSS_COL,
         'CORE_COLUMN = %d' % CORE_COL,
         'LEVEL3_COLUMNS = %d' % three.cols]
for number, level in enumerate(LEVELS, 1):
    level.spawns.sort()
    assert len(level.spawns) <= 85 and level.cols <= 255
    for c, r, kind in level.spawns:
        assert level.grid[r][c] in '.,L', '%s: spawn %s at %d,%d is inside a wall' % (level.name, kind, c, r)
        assert kind in KINDS
    lines.append('; Level %d: %s. Map:' % (number, level.name))
    overlay = [row[:] for row in level.grid]
    for c, r, kind in level.spawns:
        overlay[r][c] = kind
    for row in overlay:
        lines.append(';   ' + ''.join(row))
    lines.append('level%d_data:' % number)
    for c in range(level.cols):
        values = [level.metatile(r, c) for r in range(ROWS)] + [0]
        lines.append('    .byte ' + ', '.join(str(v) for v in values))
    lines.append('; Spawn list, sorted by column: (column, row, kind) triples.')
    lines.append('level%d_spawns:' % number)
    for c, r, kind in level.spawns:
        lines.append('    .byte %d, %d, %d' % (c, r, KINDS[kind]))

lines.append('; Per level (LEVEL_ENTRY bytes, copied to lvl_* in RAM): map, columns,')
lines.append('; camera limit, spawn list and count, boss kind, exit x (0 = none),')
lines.append('; background palette, mode (0 normal, 1 the collapse).')
lines.append('LEVEL_ENTRY = 14')
lines.append('level_table:')
for number, level in enumerate(LEVELS, 1):
    lines.append('    .word level%d_data' % number)
    lines.append('    .byte %d' % level.cols)
    lines.append('    .word %d' % (level.cols * 16 - 256))
    lines.append('    .word level%d_spawns' % number)
    lines.append('    .byte %d, %d' % (len(level.spawns), level.boss))
    lines.append('    .word %d' % (level.exit_col * 16))
    lines.append('    .word %s' % level.palette)
    lines.append('    .byte %d' % level.mode)
open(sys.argv[1], 'w').write('\n'.join(lines) + '\n')

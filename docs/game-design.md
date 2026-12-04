# Rostbit – our own example game

A small, original side-view platformer for the NES, built with the project's
assembler and playable in matnes. All content (code, graphics, sound, names)
is our own. **Licence: © Mattias Lasersköld, all rights reserved** until the
owner chooses otherwise; the source files are marked accordingly and the game
is not released under a free licence. The project's test programs (TROM) are
separate and may be CC0. The game is inspired by the *genre* (run, jump,
shoot, boss fights), but copies no characters, levels, graphics or music from
other games.

Status: complete. Four levels, two bosses, the magnet boots, passwords and a
time attack mode; see [the game's README](../examples/game/README.md) for how
it plays, how it is built and how it is tested.

## Idea

An old, abandoned mine deep underground has come back to life: the machines
run by themselves and the tunnels fill up with broken robots. You are
**Bitt**, a small salvage robot with a lamp on its head and a spark gun in
its arm. Make your way down through the mine, collect spare parts and switch
off *the Core* that controls everything.

Tone: a little lonely and dark, but charming. Dark backgrounds with warm lamp
light, rust and green patches of moss.

## Controls

| Button | Action |
|---|---|
| Left/right | Run (short acceleration, clear braking) |
| A | Jump. Release early for a lower jump (variable height) |
| B | Fire a spark forwards, at most three on screen at once |
| Hold B ~1 s, release | Charged shot that passes through several enemies |
| Start | Pause |

## Core mechanics

- **Movement and jumps** must feel exact: a fixed jump arc, a little "coyote
  time" (a few frames after the edge) and a buffered jump just before
  landing.
- **The spark gun**: short, fast shots; charging shows as a blinking palette.
- **Magnet boots** (our own twist, picked up in level 2): under blue magnet
  plates in the ceiling Bitt can jump up and hold A to stick to the plate and
  walk on the ceiling until the plate ends or A is released. This makes
  levels with puzzles and alternative routes.
- **Energy**: 8 health steps in the HUD. Batteries refill, bolts give points
  and 100 bolts give an extra life.
- **Checkpoints**: lamps on the wall that light up when you pass them.

## Enemies (first level)

| Name | Behaviour |
|---|---|
| Crawler | Walks back and forth on a platform, turns at edges |
| Hopper | Jumps towards the player at regular intervals |
| Flyer | Flying drone on a wave path, dives when the player is below |
| Turret | Stands still, fires slow bullets in four directions |

## Level 1: The Shaft (MVP)

A horizontally scrolling level, about 8–10 screens wide, built from 16×16
metatiles. Rising difficulty: a calm start, a few pits, a section with
moving platforms, a checkpoint in the middle. It ends with a boss room.

**Boss: The Drill** – a large drilling machine that moves between the walls of
its room, drills loose rocks that fall from the ceiling and becomes
vulnerable when its drill is stuck in the wall.

## Level 2: The Magnet Halls

Deeper down the rock turns violet. The magnet boots lie at the start; blue
magnet plates line the ceiling over pits and over a wall too high to jump.
Bitt hangs upside down from a plate while A is held and walks along it; a gap
between plates is crossed by dropping onto a pillar and jumping up again. The
level ends at the gate of the Core.

## Level 3: The Core

Red-hot rock around the Core: the skills of both earlier levels once more,
then the Core's chamber. **Boss: the Core** – a machine sphere floating high
up. It keeps its shield closed and fires spreads of bullets at the floor,
then opens its eye for a while. The eye is out of reach from the floor; Bitt
must hang from the magnet plate in the chamber's ceiling to shoot it, and
drop to safety before the next spread.

## Level 4: The Collapse (the final twist)

Switching off the Core was not the end: the mine starts to cave in. The
screen scrolls on by itself, the falling earth behind Bitt crushes him if it
catches him against a wall, and rocks rain down ahead. Every skill once more,
in a hurry, up to the lift. The ending: Bitt sees the sun again.

## Modes

- **Passwords**: every level-clear screen shows a four-letter password for the
  next level, entered from the title menu.
- **Time attack**: one level against the clock, deaths cost time instead of
  lives, and the session's best time per level is shown (no battery RAM).

## Technical frame

- **Mapper 0 / NROM-256**: 32 KiB PRG, 8 KiB CHR-ROM (via ASM5). Switch to a
  larger mapper only if the content needs it.
- 8×8 sprites, player figure 16×24 (2×3 sprites), enemies 16×16.
- Horizontal scrolling with vertical mirroring; a new column is drawn in
  vblank.
- Sprite-0 hit or a static HUD at the top for score and energy.
- Sound: a simple sound driver for pulse/triangle/noise (E1), a few effects
  (jump, shot, hit, pickup) and a short looping melody.
- NTSC by default; it must also run on PAL (physics per frame, but tested in
  both).

## Graphics

We generate our own pixel art as placeholders: Bitt, enemies, tiles for the
mine, items, digits and a small font. The owner can replace a PNG (4 colours
per palette, 8×8 grid) with their own art at any time.

## Milestones

See SPEL1–SPEL3 in the [roadmap](sunsoft-roadmap.md); levels 2–4, the modes
and the polish followed in the same spirit.

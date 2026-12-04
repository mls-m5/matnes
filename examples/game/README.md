# Rostbit

Copyright (c) Mattias Lasersköld. All rights reserved. Not CC0: the game's
source, level data and graphics are not under a free licence (see the
[game design](../../docs/game-design.md)). The debug helpers it includes from
`examples/lib/debug.asm` are CC0.

An original platformer for the NES (NROM-256, 32 KiB PRG + 8 KiB CHR-ROM,
vertical mirroring). Bitt runs and jumps (variable height, coyote time,
buffered jump) through level 1, *The Shaft* (176 columns, eleven screens),
with a spark gun and a charged shot, four enemy types, bolts and batteries, a
HUD, three checkpoints, moving platforms and the boss **The Drill**. Music and
sound effects come from a small sound driver of its own; Start pauses.

## Playing

| Button | Action |
|---|---|
| Left/right | Run |
| A | Jump (release early for a lower jump) |
| B | Spark forwards, at most three at a time |
| Hold B ~1 s, release | Charged shot (3 damage, passes through enemies) |
| Start | Pause (in the attract demo: stop it and start playing) |
| Select | Prints a `STATUS` line on the debug port (for tests) |

- **Energy**: 8 steps, shown as four bars top left with the number of lives
  beside them; the score is below. A hit gives 90 frames of blinking
  invulnerability and a knockback. Energy 0 or a pit costs a life; after a
  short pause Bitt restarts at the last checkpoint with full energy. With no
  lives left: a GAME OVER screen, then the title.
- **Enemies** (teal): Crawler (2 HP, walks back and forth and turns at edges),
  Hopper (3 HP, jumps towards Bitt and can jump over shots), Flyer (2 HP,
  sways in a wave and dives when Bitt is below) and Turret (4 HP, fires slow
  bullets in four directions). Score 100/200/300/500.
- **Items**: bolt 50 points (100 bolts give an extra life), battery +4 energy.
  Collected items do not come back; enemies return when you leave a place and
  come back, or after a death.
- **Checkpoint**: the lamp lights up (grey → warm) when Bitt reaches it.
- **Moving platforms** (grey metal) glide 64 px back and forth over the wide
  pit and carry Bitt along.
- **The Drill**: once Bitt has dropped into the boss room the camera locks.
  The Drill charges from wall to wall (jump over it), drills itself stuck and
  then glows warm: only then does it take damage (20 HP; spark 1, charged
  shot 3). Each time it is stuck three rocks fall from the ceiling at fixed
  spots away from the wall; the rocks can be shot. Other shots bounce off.
  Winning gives 5000 points and an end screen; Start leads back to the title.
- **Sound**: the melody (original, E minor, eight bars) plays on pulse 2 and
  the triangle, faster in the boss room, with a fanfare after the win. The
  effects (jump, shot, hit, explosion, damage, pickup, checkpoint, death,
  rumbling ceiling, bounce, pause) use pulse 1 and noise and never cut the
  music. Pitches come from an NTSC or a PAL table; the region is measured at
  reset.

## Building and running

CMake builds `build/rostbit/rostbit.nes` (target `rostbit`, part of `all`):

```sh
matnes-png2chr examples/game/art/rostbit.png -o rostbit.chr
matnes-asm examples/game/rostbit.asm -o rostbit.nes --nrom 256 --chr rostbit.chr \
    --mirroring vertical --symbols rostbit.sym
matnes-check frames --rom rostbit.nes --frames 300 --ppm picture.ppm --debug-port \
    --hold 10-11:start --hold 20-200:right --hold 60-90:a
```

The web build also assembles Rostbit in the browser (the program menu).
Without input an attract demo starts after 150 frames. With `--debug-port`
the game reports events on stderr:

| Line | Meaning |
|---|---|
| `TITLE`, `PLAY`, `DEMO`, `END ...` | Title, game start, demo start, demo end |
| `JUMP k X=xxxx Y=yy` | Jump; k = G from the ground, C in coyote time, B buffered |
| `LAND ... PEAK=yy`, `EDGE ...`, `PIT ...` | Landing (highest point), walked over an edge, fell into a pit |
| `FIRE k X= Y=` | Shot; k = S spark, C charged |
| `HIT k HP=hh` / `KILL k X=xxxx SCORE=dddddd` | Enemy hit (hit points left) / destroyed; k = C, H, F, T, R (rock) |
| `HURT E=ee X= Y=` | Bitt hurt, energy left |
| `PICK B BOLTS=bb SCORE=...` / `PICK E E=ee` / `1UP L=ll` | Bolt, battery, extra life |
| `CHECKPOINT X= Y=` | New restart point |
| `DEATH L=ll X= Y=`, `RESPAWN X= Y= E=ee`, `GAMEOVER SCORE=...` | Death (lives left), restart, game over |
| `PAUSE` / `RESUME` | Start during play |
| `BOSS START`, `BOSS STUCK X=`, `BOSS HIT HP=hh`, `BOSS DOWN SCORE=`, `WIN SCORE=` | The boss fight |
| `STATUS E= L= BOLTS= SCORE= LAG= X= Y=` | Select: values straight from RAM; `LAG` counts frames the game did not finish in time (4 per level redraw) |

## Files

- `rostbit.asm` – memory map (zero page, object tables at `$0500`, spawn flags
  at `$0600`, boss at `$0700`), reset, main loop and NMI (OAM DMA, column,
  scroll, sound).
- `src/video.asm`, `src/title.asm` (title and end screens), `src/input.asm`
  (pad and demo input), `src/level.asm` (metatiles, column streaming, camera,
  collision), `src/player.asm` (movement, jumps, sprites), `src/events.asm`
  (demo script and debug events, which also start sound effects),
  `src/game.asm` (game flow, energy, damage, death, score), `src/sprites.asm`
  (OAM allocation, HUD, pause, hit boxes), `src/gun.asm` (the spark gun),
  `src/actors.asm` (spawn window, enemies, items, lamps, explosions, rocks,
  platforms, enemy bullets), `src/boss.asm` (The Drill, camera lock),
  `src/sound.asm` (the sound driver and the region measurement).
- `art/make_art.py` draws `art/rostbit.png` (indexed 128×256: pattern table 0
  holds the font and the mine's metatiles, table 1 Bitt, enemies, items and
  the HUD). Feel free to replace the PNG with your own art using the same
  grid and four colour indices.
- `tools/make_level.py` builds `level1.inc` from an ASCII map and a spawn list
  (`SPAWNS`: c/h/f/t enemies, o bolt, e battery, l checkpoint lamp, p moving
  platform).
- `tools/make_sound.py` builds `sound.inc`: period tables for NTSC and PAL,
  the songs (lead and bass as note/length pairs) and the sound effects
  (register values per frame).

## Tests

`test/rostbit.cmake` (CTest `rostbit`):
- runs the attract demo in NTSC and PAL and compares the event lines exactly
  (combat, pickups, damage, coyote and buffered jumps, checkpoint);
- plays with `--hold` and checks selected pixels of the title and play
  screens;
- records and replays a session (ST2), also from an embedded savestate;
- replays `test/rostbit-spel2.mnr` (the test fills in CRC and region) in NTSC
  and PAL: Crawlers die from 2 sparks, Hoppers from 3 sparks or 1 charged
  shot, bolts, battery, damage, checkpoint, death and restart. The `STATUS`
  lines check energy, lives, bolts, score and that no frame lags.

`test/rostbit_level1.cmake` (CTest `rostbit_level1`) replays
`test/rostbit-level1.mnr`, all of level 1 from the title to the won boss
fight and back to the title (3881 frames), in NTSC and PAL and compares every
debug line with `test/rostbit-level1.events`. The `STATUS` lines show
`LAG=04` all the way, so no frame runs late, not even in the boss fight. The
end screen is checked with a pixel. The sound can be inspected with
`matnes-check frames --play ... --wav sound.wav`.

Enemies run on `tick` (frames since the last start), not on the global frame
counter, so NTSC and PAL give exactly the same course of events.

Graphics (pattern table 1, sprites):

| Tiles | Contents |
|---|---|
| `$00–$11` | Bitt: stand, run, jump (16×24) |
| `$12` / `$13` | spark / charged shot (8×8) |
| `$14–$16` | moving platform (left, middle, right) |
| `$18–$1F` | Crawler, two frames (16×16, order TL TR BL BR) |
| `$20–$27` | Hopper sitting / jumping |
| `$28–$2F` | Flyer, two wing frames |
| `$30–$33` | Turret |
| `$34` / `$35` / `$36` | enemy bullet / bolt / battery |
| `$37` / `$38` | checkpoint lamp (top, post) |
| `$3B–$3E` | explosion 16×16 |
| `$40–$42` | HUD energy: 2, 1, 0 filled steps per sprite |
| `$44–$47` | falling rock 16×16 |
| `$50–$59` | digits 0–9 for the HUD |
| `$5A–$5E` | "PAUSE" |
| `$60–$6F` / `$70–$7F` | The Drill 32×32, two frames (the drill turns), row by row |

Later: the magnet boots and more levels (see the game design).

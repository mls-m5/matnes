# Rostbit

Copyright (c) Mattias Lasersköld. All rights reserved. Not CC0: the game's
source, level data and graphics are not under a free licence (see the
[game design](../../docs/game-design.md)). The debug helpers it includes from
`examples/lib/debug.asm` are CC0.

An original platformer for the NES (NROM-256, 32 KiB PRG + 8 KiB CHR-ROM,
vertical mirroring). Bitt runs and jumps (variable height, coyote time,
buffered jump) through four levels: *The Shaft* (176 columns, eleven
screens) with moving platforms and the boss **The Drill**, *The Magnet Halls*
(160 columns), where the **magnet boots** let him walk on blue plates in the
ceiling, *The Core* (112 columns) with the boss **the Core**, and *The
Collapse* (152 columns), an escape from the caving mine that scrolls by
itself. He has a spark gun and a charged shot;
there are four enemy types, bolts and batteries, a HUD and checkpoints. Music
and sound effects come from a small sound driver of its own; Start pauses.

## Playing

| Button | Action |
|---|---|
| Left/right | Run |
| A | Jump (release early for a lower jump); with the magnet boots, hold A under a magnet plate to stick to it |
| B | Spark forwards, at most three at a time |
| Hold B ~1 s, release | Charged shot (3 damage, passes through enemies) |
| Start | Pause (in the attract demo: stop it and start playing) |
| Up/down, Select | On the title: the menu (PLAY, TIME ATTACK LEVEL n, PASSWORD); left/right choose the time attack level. In play, Select prints a `STATUS` line on the debug port (for tests) |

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
- **Moving platforms** (grey metal): three platforms sway 32 px back and forth
  over the wide pit, all in step, so the gaps between them (48 px) never
  change, and carry Bitt along. Their position comes from the frame count
  since the level (or the last restart) began, not from when they appeared,
  and they are only removed far outside the screen: waiting at the edge is
  always safe.
- **The Drill**: once Bitt has dropped into the boss room the camera locks.
  The Drill charges from wall to wall (jump over it), drills itself stuck and
  then glows warm: only then does it take damage (20 HP; spark 1, charged
  shot 3). Each time it is stuck three rocks fall from the ceiling at fixed
  spots away from the wall; the rocks can be shot. Other shots bounce off.
  Winning gives 5000 points and the LEVEL 1 CLEAR screen; Start leads to
  level 2.
- **Magnet boots** (level 2): an item (a horseshoe magnet) at the start of
  The Magnet Halls. With them, jump up under a blue **magnet plate** and hold
  A: Bitt sticks to it upside down and walks along the ceiling (he can shoot
  but not jump) until the plate ends or A is released; a hit knocks him off.
  Plates cross pits, a gap between two plates is bridged by dropping onto a
  pillar and jumping up again (coyote time helps), and a wall too high to
  jump is passed on the ceiling.
- **The Core's gate** ends level 2 (LEVEL 2 CLEAR); Start leads to level 3.
- **Level 3, The Core**: red-hot rock, a ceiling walk, a Turret, the swaying
  platforms again and a last ledge into the Core's chamber.
- **The Core**: a sphere floating high on the right of its chamber (16 HP;
  10000 points). Its shield stays closed for two seconds and fires one spread
  of three bullets (straight left, left and down, steeply down: the floor is
  dangerous, the top of the block is not), then opens for about 1.7 seconds.
  Only the open eye takes damage, and it is too high to hit from the floor:
  jump from the block up onto the ceiling plate, shoot, and drop back before
  the next spread. Winning shows LEVEL 3 CLEAR; Start leads to level 4.
- **Level 4, The Collapse** (the final twist): with the Core switched off the
  mine caves in. After two seconds the camera scrolls on by itself (0.75
  pixels per frame); the left edge of the screen pushes Bitt along and crushes
  him against a wall, and he cannot run past the right edge. Rocks keep
  falling ahead of him (shoot them or time the run). Pits, a step, a magnet
  plate, crates and a plank lead to the lift: "YOU ESCAPED THE MINE!", "BITT
  SEES THE SUN AGAIN", the credits, then the title.
- **Passwords**: each LEVEL n CLEAR screen shows the password of the next
  level (level 2 BOOT, level 3 GLOW, level 4 DUST). PASSWORD in the title menu opens the
  password screen: up/down change the blinking letter, left/right move, Start checks
  the word (a wrong one clanks) and B goes back. A password starts its level
  with three lives, no score and the magnet boots.
- **Time attack**: TIME ATTACK LEVEL n in the title menu plays one level from
  its start against the clock (minutes, seconds and frames, shown in the HUD
  instead of the score; Pause stops it). Deaths cost time, not lives. At the
  level's end a result screen shows the time and the best time of the session
  for that level (kept in RAM until power-off; "NEW BEST!" when beaten).
- **Sound**: the title theme (original, A minor) plays on the title, password
  and credits screens; the level melody (original, E minor, eight bars) plays
  on pulse 2 and the triangle, faster in the boss rooms, with a fanfare after
  a win. The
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
| `TIME ATTACK n`, `TIME m:ss:ff BEST m:ss:ff [NEW]` | Time attack started, result (frames are 60 or 50 per second by region) |
| `PASSWORD`, `PASSWORD OK`, `PASSWORD WRONG` | The password screen opened, a word accepted (then `LEVEL n`) or rejected |
| `LEVEL n`, `EXIT X=xxxx` | A new level begins, Bitt reached the level's exit |
| `CRUSH X= Y=` | The collapse's edge caught Bitt against a wall (then `DEATH`) |
| `PICK M`, `MAGNET ON X= Y=`, `MAGNET OFF X= Y=` | Magnet boots picked up, Bitt sticks to / lets go of a magnet plate |
| `BOSS START`, `BOSS STUCK X=`, `BOSS OPEN`, `BOSS HIT HP=hh`, `BOSS DOWN SCORE=`, `WIN SCORE=` | The boss fights (STUCK: The Drill, OPEN: the Core's shield) |
| `STATUS E= L= BOLTS= SCORE= LAG= OVF= X= Y=` | Select: values straight from RAM; `LAG` counts frames the game did not finish in time (4 per level redraw), `OVF` play frames where the PPU saw more than 8 sprites on a line |

## Files

- `rostbit.asm` – memory map (zero page, the current level's `lvl_*` entry,
  object tables at `$0500`, spawn flags at `$0600`, boss at `$0700`), reset,
  main loop and NMI (OAM DMA, column, scroll, sound).
- `src/video.asm`, `src/title.asm` (title, end screens and credits),
  `src/password.asm` (the password screen), `src/timeattack.asm` (time
  attack), `src/input.asm`
  (pad and demo input), `src/level.asm` (metatiles, column streaming, camera,
  collision, `load_level`), `src/player.asm` (movement, jumps, magnet boots,
  sprites), `src/events.asm`
  (demo script and debug events, which also start sound effects),
  `src/game.asm` (game flow, energy, damage, death, score), `src/sprites.asm`
  (OAM allocation, HUD, pause, hit boxes), `src/gun.asm` (the spark gun),
  `src/actors.asm` (spawn window, enemies, items, lamps, explosions, rocks,
  platforms, enemy bullets), `src/boss.asm` (boss dispatch, The Drill, camera
  lock), `src/core.asm` (the Core), `src/collapse.asm` (level 4's scrolling,
  pushing and falling rocks),
  `src/sound.asm` (the sound driver and the region measurement).
- `art/make_art.py` draws `art/rostbit.png` (indexed 128×256: pattern table 0
  holds the font and the mine's metatiles, table 1 Bitt, enemies, items and
  the HUD). Feel free to replace the PNG with your own art using the same
  grid and four colour indices.
- `tools/make_level.py` builds `levels.inc` from an ASCII map and a spawn
  list per level (c/h/f/t enemies, o bolt, e battery, b magnet boots, l
  checkpoint lamp, p moving platform; map `=` magnet plate, `D` the Core's
  gate) plus `level_table`: map, width, camera limit, spawns, boss kind, exit,
  background palette and mode (1 = the collapse) per level.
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

`test/rostbit_game.cmake` (CTest `rostbit_game`) replays
`test/rostbit-game.mnr`, the whole game from the title through both levels to
the won game, the credits and back to the title (12416 frames, all four
levels), in NTSC and PAL and
compares every debug line with `test/rostbit-game.events`. It waits eight
platform cycles at the wide pit before crossing, uses every magnet-boot
situation of level 2, fights the Core from the ceiling plate, escapes the
collapse and checks the end screens and the credits with a pixel. `test/rostbit.cmake` also plays
`test/rostbit-password.mnr` (a wrong password, then GLOW to level 3) and
`test/rostbit-timeattack.mnr` (level 3 twice against the clock in NTSC and
PAL: the first run sets the best time, the slower second keeps it). The `STATUS`
lines show that LAG only grows by the level redraws. The web smoke test
replays the same recording in WASM to the LEVEL 1 CLEAR screen. The sound can
be inspected with `matnes-check frames --play ... --wav sound.wav`.

**8 sprites per line.** The game is made for the hardware limit (on by
default in matnes-check, so the tests see it). Shadow OAM is filled in
priority order: HUD, Bitt, the boss, shots, enemies and items (starting at a
slot that rotates every frame), enemy bullets, explosions last. When a line
overflows, explosions and then sparks or actors flicker, but the HUD, Bitt
and the bosses never disappear. Neighbouring moving platforms sit on
different rows so that at most 8 platform sprites share a line.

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
| `$39` | magnet boots item |
| `$A0–$C8` | explosion: six frames (1×1, 2×2, then 3×3 sprites) |
| `$40–$42` | HUD energy: 2, 1, 0 filled steps per sprite |
| `$44–$47` | falling rock 16×16 |
| `$50–$59` | digits 0–9 for the HUD |
| `$5A–$5E` | "PAUSE" |
| `$D0–$E9` | letters A–Z (password screen) |
| `$60–$6F` / `$70–$7F` | The Drill 32×32, two frames (the drill turns), row by row |
| `$80–$8F` / `$90–$9F` | the Core 32×32: shield closed / eye open |

Background metatiles (pattern table 0): `$40–$5B` the mine (rock, moss,
metal, crate, lamp, plank, wall texture), `$5C–$5F` magnet plate, `$60–$63`
the Core's gate.

Rostbit is complete: four levels, two bosses, time attack and passwords.

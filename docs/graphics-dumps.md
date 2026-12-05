# Graphics dumps

Opt-in tools that look at what the PPU really draws, to study a game's
graphics. Both are off by default; they only watch (`PpuObserver` in
`src/nes_ppu.h`) and never change emulation. With nothing attached the PPU
tests one null pointer per sprite fetch, per visible line and per picture.

Run them headless over a recording afterwards (the main use: play normally,
record with F12, then dump), or toggle them in `matnes` while playing.

Dumps of games you bought are for your own use: never commit them to the
repository. Tests only use the project's own ROMs (Rostbit, TROMs).

## Sprite dump

```sh
matnes-check sprites --rom GAME.nes --play GAME.1.mnr --out dumps/game-sprites \
    [--frames N] [--sprite-limit on|off]
```

In `matnes`, **Shift+F12** turns the dump on and off; files go to
`ROM.sprites/` next to the ROM (for a zip entry, `ARCHIVE.zip.ENTRY.nes.sprites/`).
The window title shows `SPRITE DUMP` while it runs.

How it works:

- The PPU reports every sprite pattern row it fetches for the next line: OAM
  index, position, tile, attributes and the two pattern bytes read from CHR at
  that moment, so mid-frame CHR bank switches are seen as drawn. The sprite
  palette ($3F10-$3F1F) is read when a sprite's first row is fetched.
- Per picture, sprites whose boxes touch or overlap (8x8 and 8x16) are joined
  into composites with union-find. Fully transparent sprites are left out (they
  would glue unrelated groups together).
- A composite with a sprite that lost rows (more than eight sprites on a line,
  or cut off at the bottom) is skipped: flicker multiplexing shows it whole in
  another picture.
- The composite is drawn as on screen (flips applied, lower OAM index in
  front). Its **shape hash** covers the size and the 2-bit pixel values, its
  **palette hash** the actual colour of every pixel. Each new pair is written
  once as `SHAPE-PALETTE.png` and `SHAPE-PALETTE.json`, so palette variants of
  the same shape sort next to each other. A file already in the folder is not
  written again, so later runs only add new composites.
- `--sprite-limit off` also reports the sprites the hardware's 8-per-line
  limit hides (the same option as in `matnes`).

The PNG is indexed: index 0-63 is the NES colour (matnes' generated palette),
index 64 is transparent. The JSON lists the composite's size, where it was on
screen, the first picture it was seen in (0 = first picture of the run) and its
tiles:

```json
{
  "shape": "008d65053a0014bc",
  "palette": "b07e5c80",
  "firstPicture": 2091,
  "width": 20, "height": 24, "screenX": 112, "screenY": 168,
  "tiles": [
    {"oam": 11, "x": 0, "y": 0, "tile": 6, "height": 8, "palette": 0,
     "hflip": false, "vflip": false, "behind": false, "colours": [0, 39, 56]}
  ]
}
```

Expected junk, accepted: the player touching an enemy gives one composite of
both, score digits and other HUD sprites are dumped too, and a shape whose
overlapping sprites change OAM order may appear twice.

## Level map

```sh
matnes-check map --rom GAME.nes --play GAME.1.mnr --out dumps/game-map.png \
    [--frames N] [--keep first|last] [--min-pictures N]
```

Writes one `game-map-NNN.png` per connected section and `game-map.json`
listing them (size, first and last picture). In `matnes`, **Ctrl+F12** turns
the map on and off; sections go to `ROM.map-NNN.png` next to the ROM as they
finish, the rest when it is turned off.

How it works:

- The background layer only (no sprites), pixel by pixel with the colours as
  drawn, so mid-frame CHR bank and palette changes are kept. Pixels the game
  hides (background off, the left 8-pixel column) are left out.
- At the start of every visible line the PPU reports `v` and fine X; from them
  each line gets the picture origin it shows in the 512x480 nametable space.
  The origin shared by most lines is the play field. Lines with another origin
  are status bars behind a sprite-0 or IRQ split (Batman, Gimmick, SMB3): they
  are dropped, and a screen line that was split off at any time in a section
  leaves no pixels in that section's map (also from pictures before the split
  began, e.g. while the level had not scrolled yet).
- Origins are unwrapped from picture to picture: the change modulo one screen
  is the motion (at most 64 pixels per picture), whatever the mirroring, so a
  level longer than two screens becomes one long map.
- A new section starts after a picture without background or with one flat
  colour (blank, faded out), after a larger jump of the scroll, or when more
  than half of the pixels differ from the previous picture shifted by the
  scroll (a door or room change at the same scroll).
- Sections shorter than `--min-pictures` (default 30, half a second) are not
  written: fades and title flashes.
- `--keep first` (default): the first-seen pixel wins, so moving background
  objects leave their first position. `--keep last`: later pictures overwrite.

Limits: background animation (water, conveyor tiles) shows the frame seen
first (or last); levels that change their background while you stand still
(breaking blocks) keep their first look; a section is at most 64 Mpixels.

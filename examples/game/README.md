# Rostbit

Copyright (c) Mattias Lasersköld. All rights reserved. Not CC0: the game's
source, level data and graphics are not under a free licence (see
[speldesignen](../../docs/game-design.md)). The debug helpers it includes from
`examples/lib/debug.asm` are CC0.

Ett eget plattformsspel för NES (NROM-256, 32 KiB PRG + 8 KiB CHR-ROM, vertikal
spegling). SPEL1: titelbild, Bitt springer och hoppar (variabel höjd, coyote
time, buffrat hopp) med kollision mot 16×16-metatiles, och banan scrollar
horisontellt med en ny kolumn i varje vblank.

## Bygga och köra

CMake bygger `build/rostbit/rostbit.nes` (målet `rostbit`, del av `all`):

```sh
matnes-png2chr examples/game/art/rostbit.png -o rostbit.chr
matnes-asm examples/game/rostbit.asm -o rostbit.nes --nrom 256 --chr rostbit.chr \
    --mirroring vertical --symbols rostbit.sym
matnes-check frames --rom rostbit.nes --frames 300 --ppm bild.ppm --debug-port \
    --hold 10-11:start --hold 20-200:right --hold 60-90:a
```

Utan knapptryck startar en attract-demo efter 150 bildrutor. Med
`--debug-port` skriver spelet händelser på stderr: `TITLE`, `PLAY`/`DEMO`,
`JUMP k X=... Y=...` (k = G från marken, C i coyote time, B buffrat), `LAND ...
PEAK=...` (högsta punkten), `EDGE` (gick över en kant), `PIT` (föll ner) och
`END` (demon slut).

## Filer

- `rostbit.asm` – minneskarta, reset, huvudloop och NMI (OAM-DMA, kolumn, scroll).
- `src/video.asm`, `src/title.asm`, `src/input.asm` (handkontroll och demo-input),
  `src/level.asm` (metatiles, kolumnströmning, kamera, kollision),
  `src/player.asm` (rörelse, hopp, sprites), `src/events.asm` (spelläge,
  demoskript och debughändelser).
- `art/make_art.py` ritar `art/rostbit.png` (indexerad 128×256: mönstertabell 0
  typsnitt och gruvans metatiles, tabell 1 Bitt i tre bildrutor). Byt gärna ut
  PNG:n mot egen grafik med samma rutnät och fyra färgindex.
- `tools/make_level.py` bygger `level1.inc` från en ASCII-karta.

## Test

`test/rostbit.cmake` (CTest `rostbit`) kör attract-demon i NTSC och PAL och
jämför händelseraderna exakt, spelar med `--hold` och kontrollerar utvalda
pixlar i titelbilden och spelbilden.

## SPEL2 – påbörjat (överlämning)

Klart: sprite-grafik i `art/make_art.py` (mönstertabell 1). Den används inte än
av koden:

| Tiles | Innehåll |
|---|---|
| `$12` / `$13` | gnista / laddat skott (8×8) |
| `$18–$1F` | Krypare, två bildrutor (16×16, ordning TL TR BL BR) |
| `$20–$27` | Studsare sittande / hoppande |
| `$28–$2F` | Fladdrare, två vingbildrutor |
| `$30–$33` | Tornet |
| `$34` / `$35` / `$36` | fiendekula / bult / batteri |
| `$37` / `$38` | kontrollpunktslampa (topp, stolpe) |
| `$3B–$3E` | explosion 16×16 |
| `$40–$42` | HUD-energi: 2, 1, 0 fyllda steg per sprite |
| `$50–$59` | siffror 0–9 för HUD-poäng |

Föreslagen fortsättning (agent4):
- HUD som sprites: energi på 4 sprites (y≈8) och poäng på 6 siffersprites
  (y≈18), aldrig fler än 8 per rad.
- Objekttabeller i RAM $0500–$06FF: 3 skott, 6 fiender eller föremål och 4
  fiendekulor.
- Spawnlista från ett överlägg i `tools/make_level.py` (k/s/f/t/o/e/c), sorterad
  på kolumn, med spawn-flaggor.
- Debughändelser HIT/KILL/HURT/PICK/CHECKPOINT/DEATH för replay-test med
  `.mnr` (`matnes-check frames --record/--play`).

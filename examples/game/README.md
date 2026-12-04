# Rostbit

Copyright (c) Mattias Lasersköld. All rights reserved. Not CC0: the game's
source, level data and graphics are not under a free licence (see
[speldesignen](../../docs/game-design.md)). The debug helpers it includes from
`examples/lib/debug.asm` are CC0.

Ett eget plattformsspel för NES (NROM-256, 32 KiB PRG + 8 KiB CHR-ROM, vertikal
spegling). Bitt springer och hoppar (variabel höjd, coyote time, buffrat hopp)
genom bana 1, *Schaktet* (176 kolumner, elva skärmar), med gnistkanon och
laddat skott, fyra fiendetyper, bultar och batterier, HUD, tre
kontrollpunkter, rörliga plattformar och bossen **Borren**. Musik och
ljudeffekter kommer från en egen liten ljuddrivare; Start pausar.

## Spela

| Knapp | Handling |
|---|---|
| Vänster/höger | Springa |
| A | Hoppa (släpp tidigt för lägre hopp) |
| B | Gnista framåt, högst tre samtidigt |
| Håll B ~1 s, släpp | Laddat skott (3 i skada, går igenom flera fiender) |
| Start | Paus (i attract-demon: avbryt och börja spela) |
| Select | Skriver en `STATUS`-rad på debugporten (för test) |

- **Energi**: 8 steg, visas som fyra staplar uppe till vänster med antalet
  liv bredvid; poängen står under. En träff ger 90 bildrutors blinkande
  odödlighet och en knuff bakåt. Energi 0 eller en grop kostar ett liv; efter
  en kort paus börjar Bitt om vid senaste kontrollpunkten med full energi.
  Utan liv kvar: `GAMEOVER` och tillbaka till titeln.
- **Fiender** (turkosa): Krypare (2 HP, går fram och tillbaka och vänder vid
  kanter), Studsare (3 HP, hoppar mot Bitt och kan hoppa över skott),
  Fladdrare (2 HP, svävar i en våg och dyker när Bitt är under) och Tornet
  (4 HP, skjuter långsamma kulor åt fyra håll). Poäng 100/200/300/500.
- **Föremål**: bult 50 poäng (100 bultar ger ett extraliv), batteri +4 energi.
  Plockade föremål kommer inte tillbaka; fiender återuppstår när man har
  lämnat och kommer tillbaka till platsen eller efter en död.
- **Kontrollpunkt**: lampan tänds (grå → varm) när Bitt når den.
- **Rörliga plattformar** (grå metall) glider 64 px fram och tillbaka över den
  breda gropen och bär Bitt med sig.
- **Borren**: när Bitt hoppat ner i bossrummet låses kameran. Borren stormar
  från vägg till vägg (hoppa över den), borrar fast sig och glöder då varm:
  bara då tar den skada (20 HP; gnista 1, laddat skott 3). Varje gång den
  sitter fast faller tre stenar från taket på fasta platser bort från väggen;
  stenarna kan skjutas sönder. Andra skott studsar. Vinst ger 5000 poäng och
  en slutskärm; Start leder tillbaka till titeln.
- **Ljud**: melodin (egen, e-moll, åtta takter) går på puls 2 och triangeln,
  snabbare i bossrummet, med en fanfar efter vinsten. Effekterna (hopp, skott,
  träff, explosion, skada, plock, kontrollpunkt, död, mullrande tak, studs,
  paus) går på puls 1 och brus och avbryter aldrig musiken. Tonhöjderna kommer
  från en NTSC- eller PAL-tabell; regionen mäts vid reset.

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
`--debug-port` skriver spelet händelser på stderr:

| Rad | Betydelse |
|---|---|
| `TITLE`, `PLAY`, `DEMO`, `END ...` | Titel, spelstart, demostart, demoslut |
| `JUMP k X=xxxx Y=yy` | Hopp; k = G från marken, C i coyote time, B buffrat |
| `LAND ... PEAK=yy`, `EDGE ...`, `PIT ...` | Landning (högsta punkt), gick över en kant, föll i en grop |
| `FIRE k X= Y=` | Skott; k = S gnista, C laddat |
| `HIT k HP=hh` / `KILL k X=xxxx SCORE=dddddd` | Fiende träffad (kvarvarande HP) / förstörd; k = K, S, F, T |
| `HURT E=ee X= Y=` | Bitt skadad, energi kvar |
| `PICK B BOLTS=bb SCORE=...` / `PICK E E=ee` / `1UP L=ll` | Bult, batteri, extraliv |
| `CHECKPOINT X= Y=` | Ny omstartspunkt |
| `DEATH L=ll X= Y=`, `RESPAWN X= Y= E=ee`, `GAMEOVER SCORE=...` | Död (liv kvar), omstart, slut |
| `PAUSE` / `RESUME` | Start under spel |
| `BOSS START`, `BOSS STUCK X=`, `BOSS HIT HP=hh`, `BOSS DOWN SCORE=`, `WIN SCORE=` | Bosstriden |
| `STATUS E= L= BOLTS= SCORE= LAG= X= Y=` | Select: värden direkt ur RAM; `LAG` räknar bildrutor där spelet inte hann klart (4 per omritning av banan) |

## Filer

- `rostbit.asm` – minneskarta (nollsida, objekttabeller i `$0500`, spawnflaggor
  i `$0600`), reset, huvudloop och NMI (OAM-DMA, kolumn, scroll).
- `src/video.asm`, `src/title.asm`, `src/input.asm` (handkontroll och demo-input),
  `src/level.asm` (metatiles, kolumnströmning, kamera, kollision),
  `src/player.asm` (rörelse, hopp, sprites), `src/events.asm` (demoskript och
  debughändelser), `src/game.asm` (spelflöde, energi, skada, död, poäng),
  `src/sprites.asm` (OAM-allokering, HUD, paus, kollisionslådor), `src/gun.asm`
  (gnistkanonen), `src/actors.asm` (spawnfönster, fiender, föremål, lampor,
  explosioner, sten, plattformar, fiendekulor), `src/boss.asm` (Borren,
  kameralås), `src/sound.asm` (ljuddrivaren och regionsmätningen).
- `art/make_art.py` ritar `art/rostbit.png` (indexerad 128×256: mönstertabell 0
  typsnitt och gruvans metatiles, tabell 1 Bitt, fiender, föremål och HUD).
  Byt gärna ut PNG:n mot egen grafik med samma rutnät och fyra färgindex.
- `tools/make_level.py` bygger `level1.inc` från en ASCII-karta och en
  spawnlista (`SPAWNS`: k/s/f/t fiender, o bult, e batteri, c kontrollpunkt,
  p rörlig plattform).
- `tools/make_sound.py` bygger `sound.inc`: periodtabeller för NTSC och PAL,
  låtarna (lead och bas som not/längd-par) och ljudeffekterna (registervärden
  per bildruta).

## Test

`test/rostbit.cmake` (CTest `rostbit`):
- kör attract-demon i NTSC och PAL och jämför händelseraderna exakt (strid,
  plock, skada, coyote- och buffrat hopp, kontrollpunkt);
- spelar med `--hold` och kontrollerar utvalda pixlar i titel- och spelbilden;
- spelar in och upp en session (ST2) och från ett inbäddat savestate;
- spelar upp `test/rostbit-spel2.mnr` (CRC och region fylls i av testet) i
  NTSC och PAL: Krypare dör av 2 gnistor, Studsare av 3 gnistor eller ett
  laddat skott, bultar, batteri, skada, kontrollpunkt, död och omstart.
  `STATUS`-raderna kontrollerar energi, liv, bultar, poäng och att inga
  bildrutor laggar.

`test/rostbit_level1.cmake` (CTest `rostbit_level1`) spelar upp
`test/rostbit-level1.mnr`, hela bana 1 från titeln till vunnen boss och
tillbaka till titeln (3881 bildrutor), i NTSC och PAL och jämför varje
debugrad med `test/rostbit-level1.events`. `STATUS`-raderna visar `LAG=04`
hela vägen, alltså att ingen bildruta blir sen, inte ens i bosstriden.
Slutskärmen kontrolleras med en pixel. Ljudet kan granskas med
`matnes-check frames --play ... --wav ljud.wav`.

Fienderna styrs av `tick` (bildrutor sedan senaste start), inte av den globala
bildräknaren, så att NTSC och PAL ger exakt samma förlopp.

Grafiktabell (mönstertabell 1, sprites):

| Tiles | Innehåll |
|---|---|
| `$00–$11` | Bitt: stå, spring, hopp (16×24) |
| `$12` / `$13` | gnista / laddat skott (8×8) |
| `$18–$1F` | Krypare, två bildrutor (16×16, ordning TL TR BL BR) |
| `$20–$27` | Studsare sittande / hoppande |
| `$28–$2F` | Fladdrare, två vingbildrutor |
| `$30–$33` | Tornet |
| `$34` / `$35` / `$36` | fiendekula / bult / batteri |
| `$37` / `$38` | kontrollpunktslampa (topp, stolpe) |
| `$3B–$3E` | explosion 16×16 |
| `$40–$42` | HUD-energi: 2, 1, 0 fyllda steg per sprite |
| `$14–$16` | rörlig plattform (vänster, mitt, höger) |
| `$44–$47` | fallande sten 16×16 |
| `$50–$59` | siffror 0–9 för HUD |
| `$5A–$5D` | "PAUS" |
| `$60–$6F` / `$70–$7F` | Borren 32×32, två bildrutor (borren roterar), rad för rad |

Senare: magnetfötterna och fler banor (se speldesignen).

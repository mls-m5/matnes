# PPU (C1–C4)

`NesPpu` i `src/nes_ppu.*` är spelets PPU (2C02/2C07). Den implementerar `IPpu`
och kopplas till kassetten av `Machine` via `IPpu::attachCartridge`. Den gamla
`src/ppu.h` med `ScreenMemory` (höjd 250) används bara av den avstängda
MatGui-demon och är inte spelets PPU.

## C1: minne och CPU-register

### PPU-adressrymd (`peekVram`, `$2007`)

| Adress | Mål |
|---|---|
| `$0000..1FFF` | mappad CHR via `Cartridge::ppuRead/ppuWrite/ppuPeek`. CHR-ROM ignorerar skrivningar. |
| `$2000..2FFF` | 2 KiB CIRAM. Sidan väljs av mapperns `ciramPage` per adress: fysiska alias, inte ett namn som "horisontell". |
| `$3000..3EFF` | speglar `$2000..2EFF` |
| `$3F00..3FFF` | 32 byte palett-RAM (6 bitar); `$3F10/14/18/1C` speglar `$3F00/04/08/0C`; resten speglas var 32:e byte |

### Register

- `$2000` PPUCTRL: nametable-bitarna går till `t`. Bit 2 väljer steg 1 eller 32
  för `$2007`. NMI-flanken kommer i C2.
- `$2001` PPUMASK: gråskala (bit 0) maskar palettläsningar med `$30`.
- `$2002` PPUSTATUS: bit 7..5 kommer från status, bit 4..0 från PPU:ns I/O-latch.
  Läsning nollställer vblank och `w`. `peek` gör ingenting av detta.
- `$2003/$2004`: OAMADDR och OAMDATA. Skrivning ökar adressen och wrappar vid 256.
  Läsning ökar inte. Byte 2 i varje sprite saknar bit 2..4.
- `$2005/$2006`: tvåskrivningslatch enligt nesdev
  [PPU scrolling](https://www.nesdev.org/wiki/PPU_scrolling). Formlerna är
  `constexpr` (`writeScroll`, `writeAddress`, `writeControl`) och testas mot
  wikins räkneexempel. Andra `$2006`-skrivningen kopierar `t` till `v`.
- `$2007` PPUDATA: buffrad läsning under `$3F00`. Paletten läses direkt med
  latchens bit 7..6, och bufferten fylls då från nametablen under
  (`adress − $1000`). Steget är 1 eller 32. Det särskilda steget under
  rendering hör till C2.
- Skrivskyddade register läses som PPU:ns I/O-latch. Latchens avklingning
  modelleras inte.

### Sidoeffektsfria vyer (DBG1/DBG2)

`peekVram(address)`, `scroll()` (`v,t,x,w`), `control()`, `mask()`, `status()`,
`oamAddress()`, `oam()`, `paletteRam()`, `ciram()`, `readBuffer()`, `ioLatch()`
och `peekRegister(index)`. Inga av dem läser mappern med sidoeffekter: CHR går
via `ppuPeek`.

### Tester

`test/ppu_registers_test.cpp`:

- `static_assert` på paletteringsspeglingen och på scrollexemplet
  (`t=$616F`, därefter `v=t=$3DF0`).
- CPU-program genom bussen: `PPUADDR=$2000`, två `PPUDATA`-skrivningar och tre
  läsningar. Den första läsningen ger den gamla bufferten, den andra `$11` och
  den tredje `$22`.
- Horisontell och vertikal CIRAM-spegling via mappern, samt `$3000`-spegeln.
- Palettspeglingar, omedelbar palettläsning, påfyllning av bufferten från
  `$2F00` och gråskala.
- Steg 1/32, CHR-RAM skrivbart och CHR-ROM skrivskyddat.
- `$2002`: `peek` kvitterar inte, läsning nollställer vblank och `w`, och
  bit 4..0 kommer från latchen.
- OAM-wrap, maskade attributbitar och latchen vid läsning av skrivskyddade register.

## C2: rasterklocka, vblank/NMI och bakgrund

### Klocka

`Machine` ger PPU:n regionens `TimingProfile` via `IPpu::setTiming`.
PPU:n räknar dot `0..340` och scanline `0..scanlines−1`. Sista raden är
pre-render (NTSC 261, PAL 311). Efter påslag står PPU:n på pre-render-raden,
så att första bilden blir hel.

- Vblank sätts på 241:1. Vblank, sprite 0 och overflow rensas på pre-render:1.
- NMI-linjen är `PPUCTRL.7 && vblank`. `Machine` samplar den efter varje dot,
  och CPU:n latchar flanken. Att slå på NMI under vblank ger alltså en NMI
  direkt, och en `$2002`-läsning sänker linjen.
- NTSC: med rendering på hoppas pre-render-radens sista dot (340) över på udda
  bilder. Bilderna blir 89342/89341 dots med rendering på och 89342 med den av.
  PAL har 106392 dots i varje bild och ingen förkortad bild.
- Kapplöpningen mellan en `$2002`-läsning och vblank-flaggan på exakt 241:1
  hör till C3:s `ppu_vbl_nmi`-körning.

### Bakgrund

Hämtningar och skiftregister följer nesdev:s
[PPU rendering](https://www.nesdev.org/wiki/PPU_rendering):

- Dot 1–256 och 321–336: nametable-, attribut- och lågplan/högplan-hämtning i
  8-dot-cykler, följd av `incrementCoarseX`.
- Dot 256: `incrementFineY`. Dot 257: horisontell kopia `t→v`.
- Pre-render dot 280–304: vertikal kopia.
- Dummyhämtningar på dot 337 och 339.

Varje CHR-hämtning går genom mappern (`ppuRead`), så ett bankbyte mitt i
bilden syns från nästa hämtning. Scrollfunktionerna (`incrementCoarseX`,
`incrementFineY`, `copyHorizontal`, `copyVertical`, `attributeAddress`,
`attributeQuadrant`) är `constexpr`, används av renderaren och testas med
`static_assert`. En `$2007`-åtkomst under rendering ökar både grov X och Y.
PPUMASK bit 1 klipper de vänstra 8 bakgrundspixlarna.

Med rendering av visas bakgrundsfärgen `$3F00`. Om `v` pekar in i paletten
visas den posten i stället ("background palette hack").

### Bild

Bilden är logiskt 256×240 spelpixlar. Varje pixel skrivs som 6-bitars
färgindex i en indexbild (`completedIndices`, används av tester) och som RGBA i
`ScreenFrames::scanline(y)`. Den publiceras **en gång per bild på 241:1**,
alltså av PPU:ns egen timing och aldrig av en webbläsar-callback.
`frameNumber()` är `ScreenFrames::number()`.

RGB-paletten genereras från en modell av NTSC-kompositsignalen
(`nesRgbPalette()`), så ingen palettfil behövs. Emphasis-bitarna och PAL:s
kantblankning (översta raden och kanterna på riktig 2C07) påverkar inte
spelpixlarna ännu. Kantblankningen hör till presentationen, inte till
spellogiken eller sprite-0-hit.

### Standardmaskin

`Machine(rom)` bygger nu `NesPpu` och agent3:s `Apu2A03` för vald region.
`matnes-check` använder också `NesPpu`. Injektionskonstruktorn tar
fortfarande valfria testdubblar.

### Tester

`test/ppu_render_test.cpp`:

- `static_assert` på scrollaritmetiken och bildlängderna.
- NTSC: 89342/89341 dots med rendering på och 89342 med den av. PAL: två
  bilder är 212784 dots både med och utan rendering.
- Vblank på 241:1 och rensning på 261:1 respektive 311:1, med en
  publicering per bild.
- NMI som AND av PPUCTRL.7 och vblank, även när NMI slås på mitt i vblank.
- CPU-program vars NMI-rutin räknar bilder: 4 NMI på 4 bilder i både NTSC och
  PAL. En bild är 29780/29781 respektive 33247/33248 CPU-cykler.
- Egen tile med lågplan `80` och högplan `00`: färg 1 längst till vänster och
  bakgrundsfärg i nästa pixel. Vänsterklippning testas också.
- Attributkvadranter (TL/TR/BL/BR) och nästa attributbyte.
- Fin och grov X-scroll in i nästa nametable, samt basnametable via PPUCTRL.
- FME-7-bankbyte vid scanline 99 dot 300: rad 99 behåller den gamla CHR-banken
  och rad 100 använder den nya.
- Rendering av: bakgrundsfärgen och palettricket. `Machine(rom)` har en `NesPpu`.

## Bildutskrift: `matnes-check frames`

```sh
matnes-check frames --rom R.nes --frames N --ppm UT.ppm [--board ... --region ...]
```

Kommandot kör tills PPU:n har publicerat N bilder och skriver den sista som
binär PPM (P6, 256×240, RGB från `nesRgbPalette`). Filen skrivs först till
`UT.ppm.tmp` och döps sedan om. Budgeten är två PAL-bilder i CPU-cykler per
begärd bild; överskriden budget ger TIMEOUT och exitkod 1. Kortprofil och
region väljs som för övriga kommandon. `--hold` för knappar kommer med
handkontrollen i C4. DBG1:s `run` kan senare ta över kommandot.

Lokalt med ägarens egna dumpar (ingen bilddata i Git): efter 300 PAL-bilder,
med bara bakgrund, visar Batman (Europa) sin titelskärm och Mr. Gimmick
(Skandinavien) introtexten.

## C3: sprites, OAM-DMA och vblank/NMI-timing

### Sprites

- **Utvärdering** på dot 257 av synlig rad N väljer sprites för rad N+1:
  `0 ≤ N − Y < höjd`, vilket ger Y+1-regeln. Högst 8 sprites väljs i
  OAM-ordning. Overflow-flaggan sätts med hårdvarans diagonala bugg (`m`
  ökar tillsammans med `n`). Pre-render-raden väljer inga sprites, så rad 0
  visar aldrig sprites.
- **Hämtning** på dot 257–320: ett par (lågplan/högplan) per plats via
  mappern. Tomma platser hämtar tile `$FF`, så att en mapper ser alla åtta.
  `spritePatternAddress` (`constexpr`) räknar 8×8 med PPUCTRL bit 3, 8×16 med
  tile bit 0, och vertikal spegling. Horisontell spegling vänder bitarna
  (`reverseBits`). OAMADDR hålls på 0 under dot 257–320.
- **Pixel:** den första opaka spriten i OAM-ordning vinner bland sprites. Om
  den ligger bakom bakgrunden och bakgrunden är opak, visas bakgrunden, även
  när en senare sprite ligger framför. PPUMASK bit 2 klipper de vänstra 8
  pixlarna.
- **Sprite-0-hit:** en opak sprite-0-pixel över en opak bakgrundspixel, aldrig
  på x = 255. Klippta pixlar räknas inte. Flaggan sätts på dot x+1;
  `spriteZeroHitDot()` visar den för tester och felsökning. Hit och overflow
  rensas på pre-render:1.
- **OAMDATA:** skrivningar under rendering, och på PAL under 2C07:s tvingade
  OAM-refresh (rad 265–310) även med rendering av, skrivs inte. Bara de sex
  höga adressbitarna ökar.
- Inte modellerat: `$2004`-läsning under rendering (sekundär OAM) och
  utvärderingens exakta dot-för-dot-läsningar.

### OAM-DMA (`$4014`)

`Machine` startar DMA cykeln efter skrivningen:

- En halt-cykel, och en justeringscykel om den första överföringen annars
  skulle hamna på en udda ("put") CPU-cykel.
- Därefter 256 par: läsning via den riktiga CPU-bussen (med sidoeffekter och
  observer) och skrivning till `$2004`.
- Totalt 513 eller 514 cykler. Överföringen startar på aktuell OAMADDR och
  wrappar vid 256.
- CPU:n hålls, medan mapper, APU och PPU fortsätter klockas.

`oamDmaActive()` och `oamDmaTransfers()` är diagnostik. DMC-DMA och
konflikter med den hör till E2.

### Vblank/NMI-timing

- En `$2002`-läsning när nästa dot är 241:1 returnerar 0 och undertrycker
  flaggan och NMI för den bilden.
- NMI-utgången går hög först två dots efter att flaggan satts. En läsning
  inom det fönstret returnerar flaggan satt men ger ingen NMI.
- Beslutet om att hoppa över den udda bildens dot fattas från PPUMASK på
  dot 338 av pre-render-raden. Dot 337 är för tidigt och 339 för sent enligt
  `10-even_odd_timing`. Därefter hoppas dot 340 över.

### Publika test-ROM:ar

Körda lokalt från `christopherpow/nes-test-roms` @ `95d8f621`, under
ignorerade `build/external/`. De finns inte i Git eller CI.

- `ppu_vbl_nmi/rom_singles` (NTSC), via `matnes-check blargg`: alla 10
  passerar. 01 vbl_basics, 02 vbl_set_time, 03 vbl_clear_time, 04
  nmi_control, 05 nmi_timing, 06 suppression, 07 nmi_on_timing, 08
  nmi_off_timing, 09 even_odd_frames och 10 even_odd_timing ger alla
  status 0. Samlings-ROM:en `ppu_vbl_nmi.nes` använder mapper 1 och kan inte
  köras.
- `sprite_hit_tests_2005.10.05`: resultatet visas på skärmen, så det lästes
  via `matnes-check frames --frames 240`. Alla 11 visar "PASSED": 01 basics,
  02 alignment, 03 corners, 04 flip, 05 left_clip, 06 right_edge, 07
  screen_bottom, 08 double_height, 09 timing_basics, 10 timing_order och
  11 edge_timing.

### Tester

`test/ppu_sprites_test.cpp`:

- `static_assert` på mönsteradresser och bitvändning.
- Y+1-regeln, högst 8 sprites och overflow-flaggan.
- OAM-prioritet med en "bakom"-sprite, X/Y-spegling, 8×16 och vänsterklipp.
- Sprite-0-hit med exakt dot (51·341+41). Ingen träff för transparent
  sprite 0, för x = 255 eller utan bakgrund.
- OAMDATA under rendering, i tidig PAL-vblank och under PAL:s refreshfönster.
- OAM-DMA i båda pariteterna (513 och 514 cykler), med start på OAMADDR=5 och
  wrap. Mappern klockas varje hållen cykel.

`test/ppu_render_test.cpp` har även tester för NMI-fördröjningen och
undertryckningen.

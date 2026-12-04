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

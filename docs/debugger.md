# DBG2: felsökningsvy i native och webb

All data kommer från sidoeffektsfria vyer: `peek`, `NesPpu::peekVram`,
`oam()`, `paletteRam()`, `scroll()` och mapperns/APU:ns inspektionsfunktioner.
Inga panelanrop klockar maskinen, gör busscykler eller ändrar öppen buss;
`test/debug_view_test.cpp` kontrollerar det. Det enda som skriver är
RAM-sökningens **lås**, som uttryckliga debuggerskrivningar till internt RAM
mellan bilder (`Machine::pokeRam`, ingen busscykel).

## Gemensam modell: `src/debug_view.*`

- **Bilder:**
  - `patternTables(ppu, palett)`: 256×128, båda tabellerna, med vald palett 0–7.
  - `nametables(ppu)`: 512×480, med scrollfönstret från `t` och fin X utritat
    i rött (wrappar).
  - `paletteSwatches(ppu)`: de 32 palettposterna.
- **Text:**
  - `cpuText`: PC, A, X, Y, P med flaggorna `NV-BDIZC`, SP, cykel och bild.
  - `ppuText`: CTRL, MASK, STATUS, `v`/`t`/`x`/`w`, rad/dot och OAMADDR.
  - `oamText`: 64 rader.
  - `mapperText`: `IMapper::describeState()`. FME-7 visar kommando, `$6000`,
    PRG- och CHR-banker, CIRAM-läge och IRQ-räknare/-flaggor; NROM visar sin
    profil.
  - `apuText`: kanalernas utnivå, längd, period och IRQ-flaggor.
- **RAM:** `ramText` visar hex med `[..]` runt bytes som ändrats sedan förra
  bilden. Sessionen tar en RAM-ögonblicksbild före varje bild när felsökning
  är på.
- **RAM-sökning** (`RamSearch`, ST3:s sökdel):
  - Start med alla 2048 adresser.
  - Filtren ändrats, oförändrad, ökat, minskat och lika med ett värde, alltid
    jämfört med föregående filtrerings ögonblicksbild (mellan bilder eller
    steg).
  - Lås: `lock(adress, värde)` håller ett värde efter varje bild.
- **Stegning** i `EmulatorSession`: `stepInstruction()` kör CPU-cykler till
  nästa instruktionsgräns (även genom DMA), och `stepPicture()` kör en bild.
- **Debugporten** (`$401B`, DBG1) kopplas till sessionen när felsökning är
  på, och texten visas i panelen.
- En egen 5×7-font (`drawText`, siffror, A–Z och vanliga tecken) används i
  native. Den är egen, så den har inga licensfrågor.

## Native

| Tangent | Funktion |
|---|---|
| F1 | öppna/stäng felsökningsfönstret (separat SDL-fönster) |
| F2 / P | paus/fortsätt |
| F3 | ett steg (instruktion) |
| F4 | en bild framåt |
| F6 | ny RAM-sökning |
| F7 / F8 / F9 / F10 | filtrera ökat / minskat / ändrats / oförändrad |

Fönstret visar CPU, PPU, mapper, APU, RAM `$0000–$01FF` med ändringar,
sökträffar, debugportens text, OAM i fyra spalter, paletten, mönstertabellerna
(2×) och nametables med scrollfönstret. Det uppdateras fyra gånger per sekund
under körning och direkt efter ett steg. Lås finns i webbpanelen och i API:t
men ännu inte som tangent i native.

`matnes ROM --exit-after N --debug-snapshot UT.ppm` skriver samma
fönsterbild till en fil. Det gör att fönstret kan kontrolleras utan skärm.

## Webb

Kryssrutan *Visa felsökningspanel* öppnar en HTML-sidopanel med samma
innehåll:
- Paus, ett steg, en bild framåt och fortsätt.
- Palett, mönstertabeller med valbar palett och nametables som canvas.
- Text för CPU, PPU, OAM, mapper, APU, RAM och debugporten.
- RAM-sökning med filter, värde, lås och lås upp.

Panelen läses 4 gånger per sekund under körning och direkt efter steg.
WASM-API:t är `matnes_set_debugging`, `matnes_step_instruction`,
`matnes_debug_text(0..6)`, `matnes_debug_image(0..2, palett)` med bredd och
höjd, `matnes_search_start`, `matnes_search_filter`,
`matnes_search_results`, `matnes_lock` och `matnes_unlock`.
Pages-rökskriptet testar API:t: texter, bildstorlekar, ett steg, en sökning
som hittar sprite-X `$13` när B hålls, och ett lås som håller `$40`.
Webbsidan är inte provad i en riktig webbläsare här, eftersom Chromium saknar
systembibliotek.

## Tester

`test/debug_view_test.cpp`:
- Panelerna lämnar klockor och öppen buss orörda.
- RAM-markeringen av ändrade byte.
- Sökning som hittar en ökande räknare (`$20`), en minskande (`$22`) och ett
  likhetsvärde, samt lås som håller och släpper.
- Instruktionssteg.
- Scrollramen och fonten.

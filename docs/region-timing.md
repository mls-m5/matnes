# B6: regionklocka (NTSC/PAL)

## TimingProfile

`src/timing_profile.h` definierar `Region { Ntsc, Pal }` och `TimingProfile`:

| Fält | NTSC | PAL |
|---|---|---|
| master (Hz, exakt bråk) | 236 250 000 / 11 ≈ 21,477 MHz | 53 203 425 / 2 ≈ 26,602 MHz |
| `cpuDivider` | 12 (≈ 1,789773 MHz) | 16 (≈ 1,662607 MHz) |
| `ppuDivider` | 4 | 5 |
| `scanlines` | 262 | 312 |
| `oddFrameSkip` | ja | nej |
| `apuTables` | noise-, DMC- och frame-counter-tabeller för NTSC | motsvarande för PAL |

Källa: nesdev [Cycle reference chart](https://www.nesdev.org/wiki/Cycle_reference_chart).
APU-tabellerna kommer från nesdev:s APU Noise, APU DMC och APU Frame Counter.
De används inte förrän i E1/E2 och verifieras med APU-testerna där.

Regionen är en egenskap hos **maskinen**, inte hos mappern. Typen `Region`
definieras i B5:s `board_profile.h`. `Machine` väljer klocka i den här ordningen:

1. Ett explicit argument: `Machine(rom, Region::Pal)` eller den fulla
   konstruktorns sista parameter.
2. Annars kassettens kortprofil (B5). Den kan komma från en känd PRG+CHR-hash
   (`A713DD30` → PAL, `03EC46AF` → NTSC), från en explicit profil eller från
   headern.
3. Utan profil (injicerad testmapper): NTSC.

Maskinen härleder aldrig själv regionen ur ROM-data. Hashtabellen finns bara
i kortprofilen.

## Heltalsklockning

Varje CPU-cykel lägger `cpuDivider` till PPU-fasen. Så länge fasen är minst
`ppuDivider` körs en dot och `ppuDivider` dras av (`ppuDotsForCpuCycle`).
NTSC ger alltid exakt tre dots med fasen 0. PAL ger mönstret 3,3,3,3,4, alltså
16 dots per 5 CPU-cykler. Resten (`Machine::ppuPhase()`) ligger kvar mellan
instruktioner, under stall/DMA och mellan bilder. Det finns ingen flyttalsfart
och ingen `fps=50` ovanpå NTSC-maskinen.

Mapper och APU klockas fortfarande en gång per CPU-cykel i båda regionerna.
En mapper-IRQ efter N CPU-cykler kommer alltså efter N cykler även i PAL, men
efter fler dots.

## Val av region

- `matnes-check`: B5:s `--board nrom|fme7|5b --region ntsc|pal` ger en
  explicit profil, och maskinen klockas efter profilens region. Laddningsraden
  (`Loaded board=... region=pal ...`) visar vad som valdes. nestest-referensen
  är NTSC och vägrar `--region pal`.
- Webben har en regionväljare som gäller nästa ROM som öppnas. Förvalet är
  *Automatisk (kortprofil)*; NTSC och PAL skriver över profilens region.
  `matnes_load(data, size, choice)` tar 0 = auto, 1 = NTSC och 2 = PAL; andra
  värden ger fel. `matnes_region()` returnerar 0 för NTSC, 1 för PAL och −1 om
  inget är laddat. En okänd mapper 69-dump ger B5:s fel; kortval på webben är
  inte en del av B6.
- Blarggs fördröjda reset använder maskinens CPU-klocka: minst 100 ms blir
  178978 NTSC-cykler och 166261 PAL-cykler.

## Tester

`test/timing_test.cpp`:

- `static_assert` på samma ackumulator som maskinen använder:
  - 5 PAL-cykler ger 16 dots och 1000 ger 3200. NTSC ger 3000 per 1000.
  - En uppdelad körning ger samma totalsumma.
  - Delare, CPU- och PPU-frekvenser, scanlines och delar av APU-tabellerna.
- Körtidstester:
  - PAL-maskin: kallstarten ger 7 cykler, 22 dots och fasen 2. Därefter ger
    5 cykler +16 dots och 1000 cykler +3200 dots, med 1000 mapper- och
    APU-klockor.
  - Fasen bevaras genom en stall.
  - NTSC förblir exakt 3:1, även genom en stall.
- Regionen hämtas ur en explicit PAL-profil. Ett explicit maskinargument
  vinner över profilen, och en NROM med bara header blir NTSC.
- Riktig FME-7 (`Fme7Mapper`, explicit FME-7-profil) med räknare `$0010`: IRQ-linjen går hög 17
  CPU-cykler efter den aktiverande `D`-skrivningen, både i NTSC och PAL.
- Blarggs resetfördröjning för båda regionerna.

`test/check_cli.cmake`:
- `--board nrom --region pal` ger samma CPU-resultat (`$0010=$42` efter 5 cykler).
- nestest med PAL avvisas.

Pages-arbetsflödets Node-test laddar exempel-ROM:en med auto, NTSC och PAL
och avvisar val 3.

Verifierat 2026-12-04:
- CTest 21/21 i huvudlös Debug och i strikt bygge, utan nya varningar i
  ändrade filer.
- A5 oförändrad: nestest 5003 rader och 14572 cykler, och alla 16
  Blargg-deltester med samma cykeltal. Alla 16 passerar även med `--board nrom --region pal`.
- WASM-webbygget, Pages-rökskriptet lokalt och den samlade WASM-testsviten
  (18 sviter) passerar.

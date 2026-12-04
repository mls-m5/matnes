# H: prestanda, benchmark och regressionsskydd

## `matnes-check bench`

```sh
matnes-check bench --rom SPEL.nes --input REPLAY.mnr [--frames 3600] [--warmup 300] [--out RAPPORT.txt]
```

- Kör replayen (ST2) genom samma `EmulatorSession` som frontenderna, i
  replayens region. Efter replayens slut hålls dess sista knappar.
- PPU och ljudmix är på (48 kHz PCM, som tappas av varje bild). Ingen GL, vsync
  eller spårning.
- Värmer upp 300 bilder och mäter sedan 3600 bilder, var för sig, med
  `steady_clock`.
- Rapporten innehåller:
  - version (commit) och ROM:ens PRG+CHR-CRC, men inget ROM-innehåll
  - region och replaylängd
  - maskin och OS (CPU-modell eller `/proc/device-tree/model` på Pi)
  - CPU-frekvens och governor från cpufreq, temperatur efteråt
  - kompilator, byggtyp, flaggor och om LTO användes
  - medel och p50/p95/p99/max i ms per emulerad bild
  - antal bilder över budget (PAL 20 ms, NTSC 16,64 ms) och längsta följd
  - emulerade bilder per sekund och slutlig maskinhash (för jämförelse före
    och efter en optimering)

## Uppmätt (x86, inte målplattformen)

AMD Ryzen 9 5950X, Linux 7.0, gcc 12.2, Release `-O3 -DNDEBUG`, governor
powersave. Replays med ägarens dumpar: Batman (Europa) titel → första banan
(900 bilder), Mr. Gimmick titel → spelet (1600 bilder). Båda körs i PAL.
Replayerna är privata och ligger inte i Git.

| Spel | Bygge | medel | p50 | p95 | p99 | max | slutlig hash |
|---|---|---:|---:|---:|---:|---:|---|
| Batman | Release | 3,220 | 3,255 | 3,314 | 3,576 | 4,096 | `77C82D9A7A4F0E75` |
| Batman | Release + LTO | 2,606 | 2,620 | 2,709 | 3,172 | 3,482 | `77C82D9A7A4F0E75` |
| Mr. Gimmick | Release + LTO | 2,425 | 2,437 | 2,500 | 2,663 | 3,785 | `752C9CDDCC1EAFE0` |

(ms per emulerad bild; 3600 mätta bilder efter 300 bilders uppvärmning.)

**Raspberry Pi Zero 2 W: EJ MÄTT.** Ingen Pi finns i den här miljön. En
Cortex-A53 på 1 GHz är grovt räknat 8–15 gånger långsammare än maskinen ovan.
Det ger en grov uppskattning på cirka 20–40 ms per bild, vilket ligger runt
eller över de föreslagna 16 ms. En riktig mätning avgör.

## Optimering (mätstyrd, en sak åt gången)

Profilen (gprof, `-O2 -pg`, Batman-replayen) fördelade tiden ungefär så här:

| Område | Andel |
|---|---:|
| PPU per dot (`clockDot`, `fetchBackground`, `outputPixel`, `renderDot`) | ~32 % |
| `Machine::tickCpuCycle` | ~9 % |
| Ljudmix per CPU-cykel (`pulseOutput`, `mixApu`, tap, generator) | ~10 % |
| `Apu2A03::dmcDmaRequest` (anropas varje cykel) | ~6 % |
| CPU-mikrosteg | ~8 % |

1. **RGB en gång per bild:** `outputPixel` skriver bara palettindex, och
   indexbilden blir RGBA vid vblank. Cirka 2 %, inom brusnivån. Hashen är
   oförändrad.
2. **LTO** (`MATNES_LTO`, standard på i Release när kompilatorn stöder det):
   de små anropen per cykel över filgränser (APU-utnivåer, PPU och
   busskarvar) inlinas. **−17 %** (3,22 → 2,61 ms, p99 3,58 → 3,17 ms) med
   identisk slutlig hash och alla CTest-, replay- och golden-tester gröna.

Inga PPU-dots, IRQ:er eller emulerade bilder tas bort. Nästa kandidater, om
Pi-mätningen kräver det:
- cacha ljudmixen tills en kanals utnivå ändras, eller ge APU:n en
  inline-väg för utnivåerna
- `dmcDmaRequest` per cykel (agent3:s DMA-modell)
- en bakgrundspixel per 8 dots i stället för skiftregister per dot

Varje ändring ska jämföras mot samma replayers p95/p99 och hash.

## Köra benchen på en Raspberry Pi Zero 2 W

**Bygga på Pi:n** (enklast, cirka 10–20 min med 512 MB RAM; använd `-j2` och
gärna mer swap):

```sh
sudo apt install build-essential cmake git libsdl2-dev libgles-dev
git clone --recursive <repo> matnes && cd matnes
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMATNES_BUILD_GUI=OFF -DBUILD_TESTING=OFF
cmake --build build/release -j2 --target matnes-check
```

**Korskompilera** från en x86-dator (Debian/Ubuntu, 64-bitars Raspberry Pi OS):

```sh
sudo apt install g++-aarch64-linux-gnu
cmake -S . -B build/pi -DCMAKE_BUILD_TYPE=Release -DMATNES_BUILD_GUI=OFF -DBUILD_TESTING=OFF \
  -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++
cmake --build build/pi --parallel --target matnes-check
scp build/pi/matnes-check pi@raspberrypi.local:
```

(32-bitars OS: `g++-arm-linux-gnueabihf` och `arm`.)

**Köra** på Pi:n, i förgrunden, utan skrivbordsprogram som konkurrerar om
CPU:n:

```sh
vcgencmd get_throttled            # 0x0 = ingen strypning; kör igen efteråt
./matnes-check bench --rom batman.nes  --input batman.mnr  --out pi-batman.txt
./matnes-check bench --rom gimmick.nes --input gimmick.mnr --out pi-gimmick.txt
vcgencmd measure_temp; vcgencmd get_throttled
```

Replayerna spelas in på valfri maskin, med `matnes-check frames … --record`
eller F12 i fönstret. Samma replay ger samma slutliga hash på Pi:n, vilket
kontrollerar att Pi-bygget räknar likadant. Krav enligt H: p95 ≤ 16,0 ms per
bild för båda PAL-spelen. Rapportfilerna innehåller inget ROM-innehåll och
kan sparas.

## Regressionsskydd (CI)

`.github/workflows/ci.yml` körs vid push och pull request:

- **native:**
  - huvudlös Debug med hela CTest (inklusive ASM3:s assemblerexempel,
    TROM-programmen, replay- och state-CLI:t)
  - Release med LTO och hela CTest
  - SDL-frontenden genom sin riktiga loop (`native_cli`, SDL offscreen och
    dummy-ljud), samt `--version`
- **wasm:**
  - Emscripten-bygget av webbplatsen
  - `node tools/web-smoke.cjs trom`: `$42`-testet i alla regionval, demon
    (input, bild, ljud), DBG2-, ST3- och versions-API:t, replay med
    kontrollpunkter som ska vara identisk med native-golden-filen, samt de
    egna TROM-programmen `fme7` (mapper 69, IRQ-delning) och `pal-ntsc` (båda
    regionerna) via Blargg-protokollet i WASM. ROM:arna byggs med
    värdverktygen `matnes-asm` och `matnes-png2chr`.

Pages-arbetsflödet kör samma `tools/web-smoke.cjs`. Bara egna CC0-program och
licensierade exempel används.

Återstår i H:
- ett test i riktig webbläsare (öppna en lokal fil, se en spelgenererad bild,
  paus/återuppta). Det kräver Chromiums systembibliotek, vars installation
  avvisades i den här miljön.
- Pi-mätningarna.
- resultatmatrisen per spel och plattform.

Not: GCC 12 med LTO ger en falsk varning `-Wstringop-overflow` (memcpy av
8193 byte) i `test/ppu_render_test.cpp` när `RomData` flyttas in i en
`Cartridge`. Det är ett känt falsklarm för `std::string` i GCC 12. Testet
passerar, och varningen gäller bara testkod.

# H: performance, benchmark and regression protection

## `matnes-check bench`

```sh
matnes-check bench --rom GAME.nes --input REPLAY.mnr [--frames 3600] [--warmup 300] [--out REPORT.txt]
```

- Runs the replay (ST2) through the same `EmulatorSession` as the frontends, in
  the replay's region. After the replay ends, its last buttons are held.
- PPU and audio mix are on (48 kHz PCM, drained every picture). No GL, vsync
  or tracing.
- Warms up for 300 pictures and then measures 3600 pictures, one at a time, with
  `steady_clock`.
- The report contains:
  - version (commit) and the ROM's PRG+CHR CRC, but no ROM content
  - region and replay length
  - machine and OS (CPU model or `/proc/device-tree/model` on a Pi)
  - CPU frequency and governor from cpufreq, temperature afterwards
  - compiler, build type, flags and whether LTO was used
  - mean and p50/p95/p99/max in ms per emulated picture
  - number of pictures over budget (PAL 20 ms, NTSC 16.64 ms) and the longest run
  - emulated pictures per second and the final machine hash (for comparison before
    and after an optimization)

## Measured (x86, not the target platform)

AMD Ryzen 9 5950X, Linux 7.0, gcc 12.2, Release `-O3 -DNDEBUG`, governor
powersave. Replays with the owner's dumps: Batman (Europe) title → first level
(900 pictures), Mr. Gimmick title → the game (1600 pictures). Both run in PAL.
The replays are private and are not in Git.

| Game | Build | mean | p50 | p95 | p99 | max | final hash |
|---|---|---:|---:|---:|---:|---:|---|
| Batman | Release | 3.220 | 3.255 | 3.314 | 3.576 | 4.096 | `77C82D9A7A4F0E75` |
| Batman | Release + LTO | 2.606 | 2.620 | 2.709 | 3.172 | 3.482 | `77C82D9A7A4F0E75` |
| Mr. Gimmick | Release + LTO | 2.425 | 2.437 | 2.500 | 2.663 | 3.785 | `752C9CDDCC1EAFE0` |

(ms per emulated picture; 3600 measured pictures after a 300-picture warm-up.)

**Raspberry Pi Zero 2 W: NOT MEASURED.** There is no Pi in this environment. A
Cortex-A53 at 1 GHz is roughly 8–15 times slower than the machine above.
That gives a rough estimate of about 20–40 ms per picture, which is around
or above the proposed 16 ms. A real measurement will decide.

## Optimization (measurement-driven, one thing at a time)

The profile (gprof, `-O2 -pg`, the Batman replay) distributed the time roughly like this:

| Area | Share |
|---|---:|
| PPU per dot (`clockDot`, `fetchBackground`, `outputPixel`, `renderDot`) | ~32 % |
| `Machine::tickCpuCycle` | ~9 % |
| Audio mix per CPU cycle (`pulseOutput`, `mixApu`, tap, generator) | ~10 % |
| `Apu2A03::dmcDmaRequest` (called every cycle) | ~6 % |
| CPU micro-steps | ~8 % |

1. **RGB once per picture:** `outputPixel` only writes the palette index, and
   the index picture becomes RGBA at vblank. About 2 %, within the noise. The hash is
   unchanged.
2. **LTO** (`MATNES_LTO`, on by default in Release when the compiler supports it):
   the small per-cycle calls across file boundaries (APU output levels, PPU and
   bus seams) are inlined. **−17 %** (3.22 → 2.61 ms, p99 3.58 → 3.17 ms) with
   an identical final hash and all CTest, replay and golden tests green.

No PPU dots, IRQs or emulated pictures are removed. The next candidates, if
the Pi measurement requires it:
- cache the audio mix until a channel's output level changes, or give the APU an
  inline path for the output levels
- `dmcDmaRequest` per cycle (agent3's DMA model)
- one background pixel per 8 dots instead of shift registers per dot

Every change should be compared against the same replays' p95/p99 and hash.

## Running the bench on a Raspberry Pi Zero 2 W

**Building on the Pi** (simplest, about 10–20 min with 512 MB RAM; use `-j2` and
preferably more swap):

```sh
sudo apt install build-essential cmake git libsdl2-dev libgles-dev
git clone --recursive <repo> matnes && cd matnes
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMATNES_BUILD_GUI=OFF -DBUILD_TESTING=OFF
cmake --build build/release -j2 --target matnes-check
```

**Cross-compiling** from an x86 computer (Debian/Ubuntu, 64-bit Raspberry Pi OS):

```sh
sudo apt install g++-aarch64-linux-gnu
cmake -S . -B build/pi -DCMAKE_BUILD_TYPE=Release -DMATNES_BUILD_GUI=OFF -DBUILD_TESTING=OFF \
  -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
  -DCMAKE_CXX_COMPILER=aarch64-linux-gnu-g++
cmake --build build/pi --parallel --target matnes-check
scp build/pi/matnes-check pi@raspberrypi.local:
```

(32-bit OS: `g++-arm-linux-gnueabihf` and `arm`.)

**Running** on the Pi, in the foreground, without desktop programs competing for
the CPU:

```sh
vcgencmd get_throttled            # 0x0 = no throttling; run again afterwards
./matnes-check bench --rom batman.nes  --input batman.mnr  --out pi-batman.txt
./matnes-check bench --rom gimmick.nes --input gimmick.mnr --out pi-gimmick.txt
vcgencmd measure_temp; vcgencmd get_throttled
```

The replays are recorded on any machine, with `matnes-check frames … --record`
or F12 in the window. The same replay gives the same final hash on the Pi, which
checks that the Pi build computes the same way. Requirement per H: p95 ≤ 16.0 ms per
picture for both PAL games. The report files contain no ROM content and
can be kept.

## Regression protection (CI)

`.github/workflows/ci.yml` runs on push and pull request:

- **native:**
  - headless Debug with the full CTest (including ASM3's assembler examples,
    the TROM programs, the replay and state CLIs)
  - Release with LTO and the full CTest
  - the SDL frontend through its real loop (`native_cli`, SDL offscreen and
    dummy audio), plus `--version`
- **wasm:**
  - the Emscripten build of the web site
  - `node tools/web-smoke.cjs trom`: the `$42` test in all region choices, the demo
    (input, picture, audio), the DBG2, ST3 and version APIs, replay with
    checkpoints that must be identical to the native golden file, plus the
    project's own TROM programs `fme7` (mapper 69, IRQ split) and `pal-ntsc` (both
    regions) via the Blargg protocol in WASM. The ROMs are built with
    the host tools `matnes-asm` and `matnes-png2chr`.

The Pages workflow runs the same `tools/web-smoke.cjs`. Only the project's own CC0 programs and
licensed examples are used.

Remaining in H:
- a test in a real browser (open a local file, see a game-generated picture,
  pause/resume). It requires Chromium's system libraries, whose installation
  was refused in this environment.
- the Pi measurements.
- the results matrix per game and platform.

Note: GCC 12 with LTO gives a false `-Wstringop-overflow` warning (memcpy of
8193 bytes) in `test/ppu_render_test.cpp` when `RomData` is moved into a
`Cartridge`. It is a known false positive for `std::string` in GCC 12. The test
passes, and the warning only concerns test code.

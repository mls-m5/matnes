# B6: region clock (NTSC/PAL)

## TimingProfile

`src/timing_profile.h` defines `Region { Ntsc, Pal }` and `TimingProfile`:

| Field | NTSC | PAL |
|---|---|---|
| master (Hz, exact fraction) | 236 250 000 / 11 ≈ 21.477 MHz | 53 203 425 / 2 ≈ 26.602 MHz |
| `cpuDivider` | 12 (≈ 1.789773 MHz) | 16 (≈ 1.662607 MHz) |
| `ppuDivider` | 4 | 5 |
| `scanlines` | 262 | 312 |
| `oddFrameSkip` | yes | no |
| `apuTables` | noise, DMC and frame counter tables for NTSC | the equivalent for PAL |

Source: nesdev [Cycle reference chart](https://www.nesdev.org/wiki/Cycle_reference_chart).
The APU tables come from nesdev's APU Noise, APU DMC and APU Frame Counter.
They are not used until E1/E2 and are verified with the APU tests there.

The region is a property of the **machine**, not of the mapper. The type `Region`
is defined in B5's `board_profile.h`. `Machine` chooses the clock in this order:

1. An explicit argument: `Machine(rom, Region::Pal)` or the full
   constructor's last parameter.
2. Otherwise the cartridge's board profile (B5). It can come from a known PRG+CHR hash
   (`A713DD30` → PAL, `03EC46AF` → NTSC), from an explicit profile or from
   the header.
3. Without a profile (injected test mapper): NTSC.

The machine never derives the region from ROM data itself. The hash table exists only
in the board profile.

## Integer clocking

Each CPU cycle adds `cpuDivider` to the PPU phase. As long as the phase is at least
`ppuDivider`, one dot runs and `ppuDivider` is subtracted (`ppuDotsForCpuCycle`).
NTSC always gives exactly three dots with phase 0. PAL gives the pattern 3,3,3,3,4, i.e.
16 dots per 5 CPU cycles. The remainder (`Machine::ppuPhase()`) is kept between
instructions, during stall/DMA and between frames. There is no floating-point speed
and no `fps=50` on top of the NTSC machine.

Mapper and APU are still clocked once per CPU cycle in both regions.
A mapper IRQ after N CPU cycles thus arrives after N cycles in PAL too, but
after more dots.

## Choosing the region

- `matnes-check`: B5's `--board nrom|fme7|5b --region ntsc|pal` gives an
  explicit profile, and the machine is clocked according to the profile's region. The load line
  (`Loaded board=... region=pal ...`) shows what was chosen. The nestest reference
  is NTSC and refuses `--region pal`.
- The web has a region selector that applies to the next ROM opened. The default is
  *Automatic (board profile)*; NTSC and PAL override the profile's region.
  `matnes_load(data, size, choice)` takes 0 = auto, 1 = NTSC and 2 = PAL; other
  values give an error. `matnes_region()` returns 0 for NTSC, 1 for PAL and −1 if
  nothing is loaded. An unknown mapper 69 dump gives B5's error; board selection on the web is
  not part of B6.
- Blargg's delayed reset uses the machine's CPU clock: at least 100 ms becomes
  178978 NTSC cycles and 166261 PAL cycles.

## Tests

`test/timing_test.cpp`:

- `static_assert` on the same accumulator the machine uses:
  - 5 PAL cycles give 16 dots and 1000 give 3200. NTSC gives 3000 per 1000.
  - A split run gives the same total.
  - Dividers, CPU and PPU frequencies, scanlines and parts of the APU tables.
- Runtime tests:
  - PAL machine: the cold start gives 7 cycles, 22 dots and phase 2. After that
    5 cycles give +16 dots and 1000 cycles +3200 dots, with 1000 mapper and
    APU clocks.
  - The phase is preserved through a stall.
  - NTSC stays exactly 3:1, even through a stall.
- The region is taken from an explicit PAL profile. An explicit machine argument
  wins over the profile, and an NROM with only a header becomes NTSC.
- Real FME-7 (`Fme7Mapper`, explicit FME-7 profile) with counter `$0010`: the IRQ line goes high 17
  CPU cycles after the enabling `D` write, in both NTSC and PAL.
- Blargg's reset delay for both regions.

`test/check_cli.cmake`:
- `--board nrom --region pal` gives the same CPU result (`$0010=$42` after 5 cycles).
- nestest with PAL is rejected.

The Pages workflow's Node test loads the example ROM with auto, NTSC and PAL
and rejects choice 3.

Verified 2026-12-04:
- CTest 21/21 in headless Debug and in the strict build, with no new warnings in
  changed files.
- A5 unchanged: nestest 5003 lines and 14572 cycles, and all 16
  Blargg subtests with the same cycle counts. All 16 also pass with `--board nrom --region pal`.
- The WASM web build, the Pages smoke script locally and the combined WASM test suite
  (18 suites) pass.

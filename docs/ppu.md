# PPU (C1–C4)

`NesPpu` in `src/nes_ppu.*` is the game's PPU (2C02/2C07). It implements `IPpu`
and is connected to the cartridge by `Machine` via `IPpu::attachCartridge`. The old
`src/ppu.h` with `ScreenMemory` (height 250) is only used by the disabled
MatGui demo and is not the game's PPU.

## C1: memory and CPU registers

### PPU address space (`peekVram`, `$2007`)

| Address | Target |
|---|---|
| `$0000..1FFF` | mapped CHR via `Cartridge::ppuRead/ppuWrite/ppuPeek`. CHR-ROM ignores writes. |
| `$2000..2FFF` | 2 KiB CIRAM. The page is chosen by the mapper's `ciramPage` per address: physical aliases, not a name like "horizontal". |
| `$3000..3EFF` | mirrors `$2000..2EFF` |
| `$3F00..3FFF` | 32 bytes of palette RAM (6 bits); `$3F10/14/18/1C` mirror `$3F00/04/08/0C`; the rest mirrors every 32 bytes |

### Registers

- `$2000` PPUCTRL: the nametable bits go to `t`. Bit 2 selects increment 1 or 32
  for `$2007`. The NMI edge comes in C2.
- `$2001` PPUMASK: greyscale (bit 0) masks palette reads with `$30`.
- `$2002` PPUSTATUS: bits 7..5 come from status, bits 4..0 from the PPU's I/O latch.
  Reading clears vblank and `w`. `peek` does none of this.
- `$2003/$2004`: OAMADDR and OAMDATA. Writing increments the address and wraps at 256.
  Reading does not increment. Byte 2 of each sprite lacks bits 2..4.
- `$2005/$2006`: two-write latch per nesdev
  [PPU scrolling](https://www.nesdev.org/wiki/PPU_scrolling). The formulas are
  `constexpr` (`writeScroll`, `writeAddress`, `writeControl`) and are tested against
  the wiki's worked examples. The second `$2006` write copies `t` to `v`.
- `$2007` PPUDATA: buffered read below `$3F00`. The palette is read directly with
  the latch's bits 7..6, and the buffer is then filled from the nametable beneath
  (`address − $1000`). The increment is 1 or 32. The special increment during
  rendering belongs to C2.
- Write-only registers read as the PPU's I/O latch ("decay register"). Writes
  drive all eight bits; reads drive only the bits the PPU defines: `$2002` bits
  7..5, `$2004` all, `$2007` all below `$3F00` and bits 5..0 for the palette.
  Reading a write-only register drives nothing. A bit that has not been driven
  for 36 frames (PAL 30, about 600 ms) reads as 0 (blargg `ppu_open_bus`).

### Side-effect-free views (DBG1/DBG2)

`peekVram(address)`, `scroll()` (`v,t,x,w`), `control()`, `mask()`, `status()`,
`oamAddress()`, `oam()`, `paletteRam()`, `ciram()`, `readBuffer()`, `ioLatch()`
and `peekRegister(index)`. None of them reads the mapper with side effects: CHR goes
via `ppuPeek`.

### Tests

`test/ppu_registers_test.cpp`:

- `static_assert` on the palette mirroring and on the scroll example
  (`t=$616F`, then `v=t=$3DF0`).
- CPU program through the bus: `PPUADDR=$2000`, two `PPUDATA` writes and three
  reads. The first read returns the old buffer, the second `$11` and
  the third `$22`.
- Horizontal and vertical CIRAM mirroring via the mapper, plus the `$3000` mirror.
- Palette mirrors, immediate palette read, buffer fill from
  `$2F00` and greyscale.
- Increment 1/32, CHR-RAM writable and CHR-ROM read-only.
- `$2002`: `peek` does not acknowledge, reading clears vblank and `w`, and
  bits 4..0 come from the latch.
- OAM wrap, masked attribute bits and the latch when reading write-only registers.

## C2: raster clock, vblank/NMI and background

### Clock

`Machine` gives the PPU the region's `TimingProfile` via `IPpu::setTiming`.
The PPU counts dot `0..340` and scanline `0..scanlines−1`. The last line is
pre-render (NTSC 261, PAL 311). After power-on the PPU is on the pre-render line,
so the first picture is complete.

- Vblank is set at 241:1. Vblank, sprite 0 and overflow are cleared at pre-render:1.
- The NMI line is `PPUCTRL.7 && vblank`. `Machine` samples it after every dot,
  and the CPU latches the edge. Enabling NMI during vblank therefore gives an NMI
  immediately, and a `$2002` read lowers the line.
- NTSC: with rendering on, the last dot (340) of the pre-render line is skipped on odd
  pictures. Pictures are 89342/89341 dots with rendering on and 89342 with it off.
  PAL has 106392 dots in every picture and no shortened picture.
- The race between a `$2002` read and the vblank flag at exactly 241:1
  belongs to C3's `ppu_vbl_nmi` run.

### Background

Fetches and shift registers follow nesdev's
[PPU rendering](https://www.nesdev.org/wiki/PPU_rendering):

- Dots 1–256 and 321–336: nametable, attribute and low/high plane fetches in
  8-dot cycles, followed by `incrementCoarseX`.
- Dot 256: `incrementFineY`. Dot 257: horizontal copy `t→v`.
- Pre-render dots 280–304: vertical copy.
- Dummy fetches at dots 337 and 339.

Every CHR fetch goes through the mapper (`ppuRead`), so a bank switch in the middle of
the picture is visible from the next fetch. The scroll functions (`incrementCoarseX`,
`incrementFineY`, `copyHorizontal`, `copyVertical`, `attributeAddress`,
`attributeQuadrant`) are `constexpr`, used by the renderer and tested with
`static_assert`. A `$2007` access during rendering increments both coarse X and Y.
PPUMASK bit 1 clips the leftmost 8 background pixels.

With rendering off the background colour `$3F00` is shown. If `v` points into the palette,
that entry is shown instead ("background palette hack").

### Picture

The picture is logically 256×240 game pixels. Each pixel is written as a 6-bit
colour index into an index picture (`completedIndices`, used by tests) and as RGBA in
`ScreenFrames::scanline(y)`. It is published **once per picture at 241:1**,
i.e. by the PPU's own timing and never by a browser callback.
`frameNumber()` is `ScreenFrames::number()`.

The RGB palette is generated from a model of the NTSC composite signal
(`nesRgbPalette()`), so no palette file is needed. The emphasis bits and PAL's
border blanking (top line and the edges on a real 2C07) do not affect the
game pixels yet. Border blanking belongs to presentation, not to
game logic or sprite-0 hit.

### Default machine

`Machine(rom)` now builds `NesPpu` and agent3's `Apu2A03` for the chosen region.
`matnes-check` also uses `NesPpu`. The injection constructor still takes
optional test doubles.

### Tests

`test/ppu_render_test.cpp`:

- `static_assert` on the scroll arithmetic and the picture lengths.
- NTSC: 89342/89341 dots with rendering on and 89342 with it off. PAL: two
  pictures are 212784 dots both with and without rendering.
- Vblank at 241:1 and clearing at 261:1 and 311:1 respectively, with one
  publication per picture.
- NMI as the AND of PPUCTRL.7 and vblank, also when NMI is enabled in the middle of vblank.
- CPU program whose NMI routine counts pictures: 4 NMIs in 4 pictures in both NTSC and
  PAL. A picture is 29780/29781 and 33247/33248 CPU cycles respectively.
- Custom tile with low plane `80` and high plane `00`: colour 1 at the far left and
  background colour in the next pixel. Left clipping is also tested.
- Attribute quadrants (TL/TR/BL/BR) and the next attribute byte.
- Fine and coarse X scroll into the next nametable, plus base nametable via PPUCTRL.
- FME-7 bank switch at scanline 99 dot 300: line 99 keeps the old CHR bank
  and line 100 uses the new one.
- Rendering off: the background colour and the palette trick. `Machine(rom)` has a `NesPpu`.

## Picture output: `matnes-check frames`

```sh
matnes-check frames --rom R.nes --frames N --ppm OUT.ppm [--board ... --region ...]
```

The command runs until the PPU has published N pictures and writes the last one as
binary PPM (P6, 256×240, RGB from `nesRgbPalette`). The file is first written to
`OUT.ppm.tmp` and then renamed. The budget is two PAL pictures in CPU cycles per
requested picture; an exceeded budget gives TIMEOUT and exit code 1. Board profile and
region are chosen as for the other commands. `--hold` for buttons comes with
the controller in C4. DBG1's `run` may later take over the command.

Locally with the owner's own dumps (no picture data in Git): after 300 PAL pictures,
with background only, Batman (Europe) shows its title screen and Mr. Gimmick
(Scandinavia) the intro text.

## C3: sprites, OAM DMA and vblank/NMI timing

### Sprites

- **Evaluation** at dot 257 of visible line N selects sprites for line N+1:
  `0 ≤ N − Y < height`, which gives the Y+1 rule. At most 8 sprites are selected in
  OAM order. The overflow flag is set with the hardware's diagonal bug (`m`
  increments together with `n`). The pre-render line selects no sprites, so line 0
  never shows sprites.
- **Fetching** at dots 257–320: one pair (low/high plane) per slot via
  the mapper. Empty slots fetch tile `$FF`, so a mapper sees all eight.
  `spritePatternAddress` (`constexpr`) computes 8×8 with PPUCTRL bit 3, 8×16 with
  tile bit 0, and vertical flip. Horizontal flip reverses the bits
  (`reverseBits`). OAMADDR is held at 0 during dots 257–320.
- **Pixel:** the first opaque sprite in OAM order wins among sprites. If
  it is behind the background and the background is opaque, the background is shown, even
  when a later sprite is in front. PPUMASK bit 2 clips the leftmost 8
  pixels.
- **Sprite-0 hit:** an opaque sprite-0 pixel over an opaque background pixel, never
  at x = 255. Clipped pixels do not count. The flag is set at dot x+1;
  `spriteZeroHitDot()` exposes it for tests and debugging. Hit and overflow
  are cleared at pre-render:1.
- **OAMDATA:** writes during rendering, and on PAL during the 2C07's forced
  OAM refresh (lines 265–310) even with rendering off, are not written. Only the six
  high address bits increment.
- Not modelled: `$2004` reads during rendering (secondary OAM) and
  the evaluation's exact dot-by-dot reads.

### OAM DMA (`$4014`)

`Machine` starts DMA the cycle after the write:

- One halt cycle, and an alignment cycle if the first transfer would otherwise
  land on an odd ("put") CPU cycle.
- Then 256 pairs: a read via the real CPU bus (with side effects and
  observer) and a write to `$2004`.
- 513 or 514 cycles in total. The transfer starts at the current OAMADDR and
  wraps at 256.
- The CPU is halted, while mapper, APU and PPU keep being clocked.

`oamDmaActive()` and `oamDmaTransfers()` are diagnostics. DMC DMA and
conflicts with it belong to E2.

### Vblank/NMI timing

- A `$2002` read when the next dot is 241:1 returns 0 and suppresses
  the flag and the NMI for that picture.
- The NMI output goes high only two dots after the flag is set. A read
  within that window returns the flag set but gives no NMI.
- The decision to skip the odd picture's dot is taken from PPUMASK at
  dot 338 of the pre-render line. Dot 337 is too early and 339 too late according to
  `10-even_odd_timing`. Then dot 340 is skipped.

### Public test ROMs

Run locally from `christopherpow/nes-test-roms` @ `95d8f621`, under the
ignored `build/external/`. They are not in Git or CI.

- `ppu_vbl_nmi/rom_singles` (NTSC), via `matnes-check blargg`: all 10
  pass. 01 vbl_basics, 02 vbl_set_time, 03 vbl_clear_time, 04
  nmi_control, 05 nmi_timing, 06 suppression, 07 nmi_on_timing, 08
  nmi_off_timing, 09 even_odd_frames and 10 even_odd_timing all give
  status 0. The combined ROM `ppu_vbl_nmi.nes` uses mapper 1 and cannot
  be run.
- `sprite_hit_tests_2005.10.05`: the result is shown on screen, so it was read
  via `matnes-check frames --frames 240`. All 11 show "PASSED": 01 basics,
  02 alignment, 03 corners, 04 flip, 05 left_clip, 06 right_edge, 07
  screen_bottom, 08 double_height, 09 timing_basics, 10 timing_order and
  11 edge_timing.

### Tests

`test/ppu_sprites_test.cpp`:

- `static_assert` on pattern addresses and bit reversal.
- The Y+1 rule, at most 8 sprites and the overflow flag.
- OAM priority with a "behind" sprite, X/Y flip, 8×16 and left clipping.
- Sprite-0 hit with the exact dot (51·341+41). No hit for a transparent
  sprite 0, for x = 255 or without background.
- OAMDATA during rendering, in early PAL vblank and during PAL's refresh window.
- OAM DMA in both parities (513 and 514 cycles), starting at OAMADDR=5 and
  wrapping. The mapper is clocked every halted cycle.

`test/ppu_render_test.cpp` also has tests for the NMI delay and
suppression.

## C4: controller and first vertical test

### Controllers

`StandardControllers` (`src/machine_devices.h`) are two standard pads with
4021 shift registers. It is the default in `Machine`.

- High strobe (`$4016` bit 0) reloads the registers continuously, so reads return
  the current A button.
- The high→low transition latches the buttons.
- Each read of `$4016`/`$4017` shifts out A, B, Select, Start, Up, Down,
  Left, Right and then ones.
- Only D0 is driven by the pad; D1..D4 are 0 and D5..D7 open bus (B2), so a typical
  read returns `$40`/`$41`.
- `peek` never shifts.

Frontends and replay set **only** a button mask per port:
`Machine::setButtons(port, mask)` with `button::a … button::right`
(`IControllerPorts::setButtons`). The buttons in SDL and the web, and
clearing on lost focus, are wired in in D1 when the frontends run `Machine`.

### `matnes-check frames --hold`

`--hold F1-F2:a,b,select,start,up,down,left,right` holds the buttons on
controller 1 while pictures F1..F2 are emulated (1-based, counted in published
pictures). The flag can be repeated. `--hold2` applies to controller 2. Example: Batman
(Europe) in 60 Hz mode reaches the first level with
`--region ntsc --hold 320-330:start --hold 450-460:start` at picture 700.

`--region` without `--board` now only overrides the machine's clock and keeps
the detected board profile (known dump, bank count, RAM). This is the default 60 Hz
mode for the European releases.

### TROM `controller` and replay

`examples/tests/controller.asm` (CC0) is an NROM-128 with CHR-RAM:

- Reset uploads tiles and a small font to CHR-RAM, writes
  "CONTROLLER" and the labels `A B SL ST U D L R` for P1 and P2, and sets
  palette and OAM.
- NMI counts pictures (`$12`), does OAM DMA, draws one box per button (green
  `$2A` = pressed, grey frame `$10` = released) and reads both controllers
  (`$10`/`$11`, with A in bit 7).
- B on controller 1 moves the sprite (`$13`, start 120) one pixel per picture.
- Self-test per Blargg's RAM protocol: after 8 buttons both ports should
  read 1. CTest `trom_controller` builds the ROM with `matnes-asm` and runs
  it in NTSC and PAL.

`test/controller_test.cpp` plays back a prerecorded sequence: B during pictures
11–40, then A+Up on P1 and Start+Right on P2 during pictures 50–60. After 60
pictures RAM (`$88`, `$11`, sprite X 150) and selected pixels are checked:
the sprite `$27`, and P1 A/Up and P2 Start/Right green while the others are grey.
The check is done in both NTSC and PAL. The same test compiled with Emscripten
gives an identical result in Node, without a GPU:

```sh
em++ -std=c++20 -O2 -fexceptions -sENVIRONMENT=node -sEXIT_RUNTIME=1 -Isrc -Itest \
  -DMATNES_TROM_CONTROLLER='"/controller.asm"' \
  --embed-file examples/tests/controller.asm@/controller.asm \
  test/controller_test.cpp test/mls-unit-test/test_main.cpp <matnes_core-sources> -o controller-test.cjs
node controller-test.cjs   # Failed: 0 Passed: 5
```

### Palette

The generated NTSC palette had the hue phase 120° wrong, so red became green.
It is now decoded with the burst offset 3.9 phases (same as Bisqwit's
generator). `ppu_render_test` checks the dominant channel for
the reference colours `$16`/`$27` (red/orange), `$1A`/`$2A` (green) and `$01`/`$21`
(blue), plus black, white and grey.

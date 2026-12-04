# B1: shared machine, cartridge and deterministic clock

## Ownership and a single execution path

`Machine` in `src/machine.*` owns a `Cpu`, a `Cartridge`, an `IPpu` and
an `IApu` (before B2 they were called `IPpuClock`/`IApuClock`). The cartridge in `src/cartridge.*` keeps **all** of `RomData`,
including PRG, CHR and header, and owns its mapper. The mapper references the cartridge's
non-movable ROM buffers instead of copying banks. The machine and
the cartridge are not copyable/movable; `unique_ptr` can move their ownership
without moving the objects or invalidating bus/ROM references.

`NromMachine` in `nrom.h` is now a **type alias for the same Machine**, not a second
emulator or a separate CPU-only loop. Old diagnostic clients can keep
using the name and `tick()`, which just calls `tickCpuCycle()`. The A5 runner,
`matnes-check` and the web CPU diagnostics use the shared machine.
The old `nrom.cpp` is removed. `loadRom` and the assembler's real CLI boot
are preserved. The desktop renderer test remains separate; game frames in
the frontends belong to D1.

## Mapper contract and NROM

`IMapper` offers CPU read/write/side-effect-free peek, PPU CHR read/write/peek,
CIRAM page selection, `clockCpu()` and `irqPending()`. `Cartridge` delegates these ports
to the same owned mapper. **Mapper 69 is not implemented**: normal loading
of such a ROM still gives a clear error. An explicit injection
constructor exists for integration/test doubles; it is not mapper detection.

Mapper 0 works with 16/32 KiB PRG and 8 KiB CHR-ROM or a separate zero-filled
8 KiB CHR-RAM. CHR-ROM is read-only. NROM16 is mirrored between `$8000` and
`$C000`; NROM32 has two distinct halves. Vectors can be read before any
mapper write/clocking. The earlier diagnostic profile's 8 KiB PRG-RAM at
`$6000..7FFF` remains and survives a warm reset, without battery/file I/O.
Real board profiles/RAM configurations belong to later cartridge work.

NROM's horizontal/vertical CIRAM rule is `constexpr`, and the same function
is called by the mapper and tested statically/at runtime. Four-screen NROM and trainers
are explicitly rejected; they must not be silently modeled as an ordinary 2 KiB CIRAM board.
CHR outside `$0000..1FFF` is not owned by the mapper's CHR port. No PPU register
or nametable/palette emulation is implied by these ports.

## NTSC cycle order

A call to `tickCpuCycle()` does, in this order:

1. One CPU bus cycle via the existing microstep. During a scheduler hold
   the CPU's **elapsed** cycle counter advances, but not the instruction or bus.
2. One `Cartridge::clockCpu()` to the owned mapper.
3. One `IApu::clockCpu()`.
4. `IPpu::clockDot(cartridge)` as many times as the region's integer phase gives:
   exactly three for NTSC, three or four for PAL (see [the region clock](region-timing.md)).
5. The PPU's logically active NMI level is sent to the CPU **after every dot**,
   not just after the third. Thus a short active/inactive
   pulse within the same CPU cycle is not lost. Mapper and APU IRQ are OR-combined as levels after
   the peripheral phase and are available to the next CPU tick's polling.

The CPU bus thus comes before this cycle's mapper/APU/PPU clocking.
Bus/register effects are visible to these subsequent peripheral steps.
A4's CPU samples the previous cycle's input levels at the start of its tick;
the peripheral phase's new signals cannot retroactively change the same tick's polling.
NMI remains edge-latched and IRQ accepted according to A4's instruction boundaries.
Further PPU/APU/DMA timing tests may drive future fine corrections of
the machine order, not the frontend's callback or the wall clock.

`MachineClocks` counts actual scheduler calls to CPU/mapper/APU/PPU.
There is no wall clock, GL or audio device in this core. In ordinary
runs the CPU's absolute cycle count matches the machine's `cpuCycles`, even during
hold. A5's **explicit test initialization** can rebase the CPU trace's timestamp
from the first reference line; it does not rewrite the peripherals' actual
clock history. The budget differences in the reference runner remain unchanged.

## Cold start, reset and stall

The machine's constructor connects the cartridge, calls `Cpu::beginColdStart()` and
then runs **seven ordinary `tickCpuCycle()`**. Not even reset may skip
the mapper/APU/PPU clocking. After construction:

```text
CPU cycles = 7, mapper clocks = 7, APU clocks = 7, PPU dots = 21
SP = FD, PC from FFFC/FFFD, first instruction trace has CYC = 7
```

`Cpu::start()` remains for pure CPU component tests and uses the same
reset microsteps; `Machine` does not use an internal seven-cycle loop that would
bypass its peripherals. A warm `requestReset()` does not reset machine time or
cartridge RAM. Only the CPU reset sequence is implemented here; real
PPU/APU reset registers do not exist yet.

`stallCpuCycles(n)` adds a controlled scheduler hold. Overflow is an
error. During hold the mapper/APU/PPU and the signals continue, and the CPU's elapsed
cycle increases, while PC, registers and the partial instruction step are held.
This is **not RDY, OAM DMA or DMC DMA**: no DMA transfers or
stall-related dummy bus reads are made up. This testable seam will be replaced by/
connected to the real DMA arbitration in C3/E2.

1000 extra CPU cycles after cold start thus give the totals **1007 / 1007 /
1007 / 3021**; the difference is exactly **1000 / 1000 / 1000 / 3000**. The same difference
is proven with 1000 hold cycles in the middle of LDA, without any extra CPU bus access.

## What is explicitly only test doubles

The default peripherals are called `PpuClockCounter` and `ApuClockCounter`. They count
calls but do **not** emulate raster, vblank, palettes, audio or registers.
They generate no NMI/IRQ, framebuffer or finished frame. The old
`ppu.h`/`apu.h` prototypes are not used as a pretend game machine.

`runUntilFrame(maxCycles)` runs the same scheduler until the PPU port's published
`frameNumber()` changes; it returns `false` at the budget limit. A zero budget
advances nothing. With the default counter it always returns `false`, never a
made-up frame after a computed number of cycles. The test suite injects named
test doubles that publish a known frame/NMI/IRQ event to prove
the contract and the order, even when the CPU is held.

Remaining in the following boxes:

- ~~**B2**~~: done, see [the CPU bus address map](cpu-bus-map.md).
- **B3/B4:** real mapper 69 banks and FME-7 IRQ, not the test double's flag.
- ~~**B6**~~: done, see [the region clock](region-timing.md).
- **C:** real PPU registers/memory, raster, published game frames and OAM DMA.
- **E:** real APU, frame/DMC IRQ, sample fetching, audio and DMA interaction.
- **D1:** web/native showing these real frames instead of diagnostics.

## Tests and verified results

`test/cartridge_test.cpp` has five cases with independent bytes for PRG/CHR ownership,
NROM16/32, CHR-ROM/RAM, RAM endpoints, the CIRAM rule and explicit errors.
`test/machine_test.cpp` has eleven cases with injected, owned test doubles. They
check actual call counters (not just the machine's own totals), cold/warm
reset, exactly `bus → mapper → APU → PPU×3`, 1000 active and 1000 held cycles,
partial instruction, side-effect-free peek, a short NMI pulse between dots,
combined mapper/APU IRQ and the bounded frame contract.

- Headless Debug, strict GCC 12.2 and strict SDK native Clang: CTest **17/17**.
- Flags: `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
  No new production warnings. Older table/test warnings and the mls macro's
  unused `this` capture remain; `clang-tidy` is missing.
- The A1 trace and ASM3's real CLI boot remain and are green.
- A5 rerun via **the new Machine**: real nestest still matches
  **5003** official lines + the boundary line before `$04`, **14572** program cycles.
  All **16 OFFICIAL_ONLY standalone NROM subtests** in Blargg instr_test-v5
  pass with exactly the same cycle count as [the A5 result](cpu-reference-checks.md).
  Only local ignored external copies are used, no such data in Git/CI.
- Emscripten builds the whole web frontend. All **15 C++ suites** pass as
  WASM in Node, including machine/cartridge and boot of a custom CLI-generated ROM.
  This is not browser/PPU/APU/game acceptance.

Current combined WASM test command after native CTest has generated the custom ROM:

```sh
emcmake cmake -S . -B build/wasm -DMATNES_BUILD_GUI=OFF \
  -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/wasm --parallel
em++ -std=c++20 -fexceptions -sENVIRONMENT=node -sEXIT_RUNTIME=1 \
  -sSTACK_SIZE=4194304 -Isrc \
  -DMATNES_EXAMPLE_ROM='"web/examples/ram-smoke.nes"' \
  -DMATNES_GENERATED_ROM='"/assembled-smoke.nes"' \
  --embed-file web/examples/ram-smoke.nes \
  --embed-file build/core/asm-cli-fixture/ram-smoke.nes@/assembled-smoke.nes \
  test/machine_test.cpp test/cartridge_test.cpp test/assembler_rom_test.cpp \
  test/assembler_program_test.cpp test/assembler_test.cpp test/diagnostics_test.cpp \
  test/cpu_bus_test.cpp test/cpu_semantics_test.cpp test/opcode_test.cpp \
  test/instruction_test.cpp test/cpu_tick_test.cpp test/cpu_register_test.cpp \
  test/screen_frames_test.cpp test/trace_test.cpp test/nrom_test.cpp \
  test/cpu_io_map_test.cpp test/mapper69_test.cpp test/timing_test.cpp \
  test/mls-unit-test/test_main.cpp src/mapper69.cpp src/cpu_io_map.cpp src/machine.cpp src/cartridge.cpp \
  src/assembler_rom.cpp src/assembler.cpp src/diagnostics.cpp src/cpu.cpp \
  src/loadnes.cpp src/screen_frames.cpp -o build/wasm/core-tests.cjs
node build/wasm/core-tests.cjs
```

B2 was delivered separately; see [cpu-bus-map.md](cpu-bus-map.md).

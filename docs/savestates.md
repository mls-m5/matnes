# Savestates (ST1)

`saveMachineState(machine)` / `loadMachineState(machine, data)` in
`src/savestate.h` save and restore the whole machine mid-run, even
in the middle of an instruction or an OAM DMA.

## Format (version 6; older versions had different DMC/DMA, PPU read and latch fields and are rejected)

All little endian:

| Field | Size |
|---|---|
| `MNSS` | 4 |
| format version | u16 |
| the ROM's CRC32 over PRG followed by CHR | u32 |
| region (0 NTSC, 1 PAL) | u8 |
| sections `CPU `, `MACH`, `PPU `, `APU `, `MAPR`, `CTRL` | tag (4) + length (u32) + data |

- `CPU `: registers, microstep and instruction latches, interrupt lines and
  latches, cycle counters, open bus and 2 KiB RAM.
- `MACH`: the machine's clocks, regional PPU clock phase, stall and OAM DMA state.
- `PPU `: registers, the I/O latch with the frame number each of its bits was
  last driven (u64 × 8, version 6), v/t/x/w, OAM, palette, CIRAM, raster position,
  shift registers, sprite pipeline, vblank/NMI window and both index images
  (the RGB images are rebuilt from them).
- `APU `: all channels, frame counter with delayed write, IRQ flags and
  the DMC timer.
- `MAPR`: NROM PRG-RAM/CHR-RAM, or FME-7's commands, bank offsets, IRQ counter
  and RAM.
- `CTRL`: strobe, held buttons and shift registers.

Each component has `saveState(StateWriter&)` and `loadState(StateReader&)`
(`src/state_io.h`). Loading checks sizes and value ranges.
A wrong ROM, wrong region, wrong version or corrupt data gives `StateError` with a
readable reason and leaves the machine exactly as it was: loading first takes a
snapshot and rolls back if a later section fails.
`inspectSavestate` reads the header and section lengths, and `machineHash` hashes
RAM and the latest frame.

## Verification

```sh
matnes-check state-verify --rom GAME.nes --frames 300 --more 200
```

The command runs N frames, saves, runs M frames and hashes. Then it loads
the state, runs the same M frames again and requires the same hash and an identical
state. Locally OK for Batman (Europe), Mr. Gimmick (Scandinavia) and Rostbit.
CTest: `test/savestate_test.cpp` tests Rostbit in NTSC and PAL, TROM apu and a
synthetic FME-7 board with IRQ and bank switches. It also tests loading in the middle of
a PPU frame, in the same and in a new machine, five loads in a row, and wrong ROM,
wrong region, wrong version, truncation, extra data and a corrupt PPU section
(with restoration). The `rostbit` test runs `state-verify` via the CLI.

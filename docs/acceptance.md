# G support: replay with checkpoints

G's acceptance for Batman and Mr. Gimmick is done against a reference emulator with
the owner's own dumps. The tools here make the runs **reproducible and
comparable**. They do not encode any assumed game values: expected values
are established against a reference run.

## Checkpoints

A checkpoint file (`.checkpoints`) names pictures in an `.mnr` recording
(ST2), one per line: `picture name`, with `#` comments and strictly increasing pictures.
Picture 0 is the start state. At each checkpoint the deterministic
core status is written as `key=value`. The line contains neither version text nor
wall clock, so equal emulation gives equal text on all platforms:

| Field | Content |
|---|---|
| `pc a x y p sp cyc` | CPU registers and cycle counter |
| `ram` | FNV-1a 64 over `$0000–07FF` |
| `prgram` | FNV-1a 64 over `$6000–7FFF` as mapped (unmapped is distinguished from 0) |
| `mapper`, `irq` | the mapper's state line (FME-7: command, PRG/CHR banks, CIRAM mode, IRQ counter and flags) and the IRQ line |
| `ppu v t raster` | PPUCTRL/MASK/STATUS, `v`/`t`, scanline:dot |
| `picture` | FNV-1a 64 over the latest completed **palette index picture**, before RGB and shader |

## Commands

```sh
# Record (or F12 in native, "Record" on the web):
matnes-check frames --rom ROM.nes --frames N --ppm last.ppm --hold ... --record game.mnr
# Run and write the status per checkpoint:
matnes-check replay --rom ROM.nes --play game.mnr --checkpoints game.checkpoints --out native.txt
# The same replay in WASM (after the emcmake build of the web):
node tools/replay-wasm.cjs build/wasm/site ROM.nes game.mnr game.checkpoints > wasm.txt
# Compare: exit code 1 and the first differing checkpoint with the fields that differ
matnes-check replay --rom ROM.nes --play game.mnr --checkpoints game.checkpoints --expect wasm.txt --out again.txt
```

A difference message looks like this:

```text
first difference at checkpoint both-pads (frame 60):
  ram: expected 0000000000000000, got DB3355BC50E79956
```

The core functions are in `src/checkpoints.*` (`coreStatus`, `replay` and
`firstDifference`). The WASM exports are `matnes_replay_rom` and
`matnes_replay_demo`.

## Verified

- **The project's own CC0 program** (`test/data/controller.mnr`, `.checkpoints` and
  `.golden`), with the checkpoints start, B held, both controllers and
  end:
  - CTest `replay_cli`: native gives exactly the golden file. A modified golden file
    gives "first difference at checkpoint both-pads (frame 60)", and a
    recording for the wrong ROM is rejected.
  - The Pages smoke script runs the same replay in WASM and requires **identical** text.
  - `test/checkpoints_test.cpp` tests the parser and the diff.
- **Batman (Europe), locally with the owner's dump**, 60 Hz mode: a 900-picture
  replay (title → Start → first level → walk right, jump, shoot) with
  five checkpoints (0, 300, 500, 700, 900). Native (Debug, 17 s) and WASM
  (Release, Node, 4 s) gave **identical** values at all five: CPU, RAM,
  PRG-RAM, FME-7 banks and IRQ, PPU and picture hash. The recording and
  the checkpoints are private and are not in Git.

- **Batman (Europe) stage 1-2 in 60 Hz mode: double-exposed parallax.**
  From the owner's savestate (`matnes-slot2.mnss`, NTSC machine, paused),
  consecutive pictures alternate in rows 9-165. Cause: the game counts its
  FME-7 split chain in PAL CPU cycles. The NMI arms an IRQ ($3E20 cycles),
  that IRQ arms the next ($1300), and the second arms a third ($28C0) whose
  handler resets the chain index ($D4). On PAL the splits fall on lines
  ~78 and ~124 and the reset on ~222; on the NTSC machine on lines 119 and
  164, and the reset on ~257, after the NMI has reloaded the counter, so
  every other picture starts the chain from the wrong step and skips the
  bands. Not a core bug: with the password MDRR from a cold start, Europe
  on the PAL machine and the USA ROM on its NTSC machine both show only the
  PAUSE sprite's palette cycling (rows 50-77) between consecutive paused
  pictures. **Batman (Europe) now defaults to PAL locked, like Mr.
  Gimmick; the USA ROM (CRC 03EC46AF) is the 60 Hz choice.** Screenshots:
  `build/screenshots/batman-*.png` in agent3's worktree (not in Git).

## Remaining in G (the owner and the reference emulator)

- Record playthroughs of both games with checkpoints at all
  level transitions and the ending. Take reference pictures and positions from the same scene
  in the reference emulator.
- Compare music and effects in PAL and in 60 Hz mode, and verify on the Pi and
  in a real browser with audio and a controller.
- On a difference: report the first differing picture (via `--expect` or
  DBG2) and add a synthetic regression test once the bug is isolated.

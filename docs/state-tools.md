# ST3: command-line state tools

Built on ST1's `saveMachineState`/`loadMachineState`/`inspectSavestate`
(`docs/savestates.md`). The code is in `src/state_tools.*`, and `matnes-check`
passes the `state` subcommand on to it.

```sh
matnes-check state save --rom R.nes --frames N --out S.mnss [--region ntsc|pal]
matnes-check state load --rom R.nes --state S.mnss [--frames N] [--ppm OUT.ppm]
matnes-check state info --state S.mnss
matnes-check state diff --rom R.nes --state A.mnss --state B.mnss
matnes-check state dump --rom R.nes --state S.mnss --dir DIR
```

- **save** runs N pictures from a cold start and writes the state atomically
  (`.tmp` that is renamed). The machine hash is written to stderr.
- **load** builds the machine in the state's region, loads it, optionally runs N
  more pictures and prints PC, picture number and hash. With `--ppm` the
  picture is written too. A wrong ROM or region gives a clear error and exit code 1.
- **info** shows format version, ROM CRC, region and the section sizes.
- **diff** loads both states into separate machines and lists the differences:
  - CPU registers and cycles
  - RAM `$0000–07FF`
  - PRG-RAM `$6000–7FFF` (as mapped)
  - PPU: CTRL, MASK, STATUS, `v`/`t`/`x` and OAMADDR
  - palette, OAM and CIRAM
  - the mapper's state line

  Each region shows at most 64 lines plus "… N more". Identical states give
  `no differences`.
- **dump** writes raw `.bin` files per region:
  - `ram.bin` (2 KiB)
  - `prg-ram.bin` (8 KiB, only if `$6000–7FFF` is readable)
  - `vram.bin` (CIRAM, 2 KiB)
  - `oam.bin` (256)
  - `palette.bin` (32)
  - `chr-ram.bin` (8 KiB as mapped, only for boards with CHR-RAM)

Everything is read via `peek` and the PPU's side-effect-free views.

## Test

`test/state_cli.cmake` (CTest `state_cli`) works with the project's own program
`controller`:
- Saves after 20 and 30 pictures. Loading the 20-picture state and running 10
  more pictures gives **exactly** the 30-picture state's hash.
- `info` and `diff` (the picture counter `$0012` differs, and a state against
  itself gives no differences).
- The size of all dump files.
- Error cases: wrong ROM, missing flags, unknown action.

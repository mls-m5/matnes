# Debugging in the terminal (DBG1)

## The debug port `$401B`

`matnes-check ... --debug-port` writes every CPU write to `$401B` as a
character on stderr; `$0A` ends the line. The address is in the unused
test area `$4018..401F`, which real hardware ignores. The port is a passive
bus observer: the write takes the same cycle as otherwise and leaves open bus
like any undecoded write. Without the flag nothing is shown.
The flag works with all commands (`trace`, `blargg`, `frames`, `run`).

`examples/lib/debug.asm` (CC0) is an `.include`-able library:

```asm
    LDA #<message
    LDX #>message
    JSR dbg_print      ; zero-terminated string, uses $FE/$FF, A and Y
    LDA $10
    JSR dbg_hex        ; A as two hex digits
    JSR dbg_newline
message: .byte "HEJ $", 0
.include "../lib/debug.asm"
```

## Symbol file

`matnes-asm IN.asm -o OUT.nes --symbols OUT.sym` writes one line `ADDRESS NAME` per
label (local ones as `GLOBAL@LOCAL`) followed by constants whose value fits in
`$0000..FFFF`. The address is four hex digits.

## `matnes-check run`

```sh
matnes-check run --rom OUT.nes --frames N [--symbols OUT.sym] [--break PC|label]
                 [--watch ADR[:r|w|rw]] [--dump-ram] [--dump-ppu] [--ppm IMAGE.ppm]
                 [--debug-port] [--board ...]
```

Runs headless until N frames have been published (same cycle budget as `frames`:
two PPU frames per frame), a breakpoint is hit or a watched address is accessed.
The breakpoint stops **before** the instruction; the watch stops after the cycle
that read/wrote and reports the instruction's opcode address. The output shows the reason
and cycle, CPU registers, the last 16 instructions with label names,
`--dump-ram` (`$0000..07FF`) and `--dump-ppu` (register peek, palette RAM, OAM and
CIRAM). `--ppm` saves the latest frame as in `frames`. Exit code 0 on stop,
1 if the budget runs out.

```text
STOP: watch write $0010 = $2A by PC $C016 (STORE) cycle=214
CPU: PC:$C018 (IDLE) A:2A X:C0 Y:05 P:24 SP:FF
```

Tests: `test/debug_tools_test.cpp` (the port's text, that observation does not
change timing/open bus, the breakpoint's cycle against independent stepping, the watch's
PC, the symbol file) and `test/dbg_cli.cmake` (the whole chain with `examples/tests/debug.asm`).

## Graphics dumps

`matnes-check sprites` (and Shift+F12 in `matnes`) dumps every sprite
composite a game draws as PNG + JSON. See [graphics-dumps.md](graphics-dumps.md).

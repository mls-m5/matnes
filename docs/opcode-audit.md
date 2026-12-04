# A2: official 6502 opcode table

## Reference and check

Reference: [Obelisk 6502 Instruction Reference](https://www.nesdev.org/obelisk-6502-guide/reference.html),
fetched 2026-12-03 (the page's update date: 2008-02-17).
`test/official_opcodes.h` transcribes the tables' facts separately,
grouped per instruction: all **151** official opcodes with instruction,
addressing mode, length, base cycles and conditional cycle cost. This fixture
is not generated from the emulator's tables or assembler.

`test/opcode_test.cpp` compares the same `instructionModes` that `Cpu::tick()` uses,
both with `static_assert` and `mls-unit-test`. The check also compares the actual
instruction and addressing function pointers. Every official code occurs
exactly once; the other 105 codes are `Illegal` without handlers. Unofficial opcodes
are not implemented in A2.

## Corrections

- `$81`: STA `(zp,X)`; `$82` is not official.
- `$88`: DEY; `$89` is not official.
- `$8A`: TXA; `$8B` is not official.
- `$8C`: STY absolute; `$8D`: STA absolute.
- `$20`: JSR absolute, three bytes and six base cycles.
- All eight branch opcodes have relative mode, two bytes and two base cycles.
- BRK's seven base cycles belong to implied, not relative.
- `$6C` uses the indirect address handler `absoluteIndirect`, not the old
  simple memory read `indirect`. Both internal mode names `Indirect` and
  `AbsoluteIndirect` get length three and use the same five-cycle rule.
- `ConditionalCycles` separates the indexed page cost from the branch cost:
  `PageCross` = +1 on page cross; `BranchTakenAndPageCross` = +1 if taken and
  a further +1 if the taken branch crosses a page. Stores and RMW have a fixed
  base cost and no conditional index cost.

Runtime tests use hand-written bytes on the real CPU/RAM bus:
`A9 42 A0 11 8D 34 02` gives `$0234=$42` after eight cycles, not `$11`.
Separate tests cover STY/STX absolute, STA `(zp,X)`, DEY/TXA, BNE not taken,
JSR's operand length/base cycles and errors for `$02/$82/$89/$8B` with PC and opcode
in the diagnostics. All runs have a fixed tick budget.

## Scope relative to A3/A4

This is a **decoding and metadata gate**, not proof of a correct CPU.
Page cost and branch cost are verified as metadata; indexed reads
do not yet apply the page cost dynamically. Taken branches, negative relative
operands, zero-page wrap, `(zp),Y`, indirect JMP's target calculation and NMOS wrap,
ALU flags and stack/return addresses remain for A3. For example, a green
JSR test here proves neither stack placement nor RTS. BRK is one byte in the reference's
decoding table; its special return address after the padding byte and
interrupt sequence belong to later work.

A4 remains for actual bus cycles, dummy reads, store/RMW timing and
interrupt sequences. Even with the right handler, the addressing function can still
read an I/O register unnecessarily before a store. Execution still happens on the first
tick followed by a countdown. Do not change these semantics through special cases in
the opcode table.

## Validation

- Headless Debug build, GCC 12.2: CTest **8/8**.
- Headless strict Debug build: CTest **8/8**, flags
  `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
- No new project warning signatures compared with A1's strict build log;
  no warnings from the new test files. Existing CPU/table warnings
  are left to the relevant later tasks.
- Clang/clang-tidy are not available in the environment and have not been run.

## Unofficial opcodes

The CPU now decodes all stable unofficial NMOS opcodes according to nesdev
"CPU unofficial opcodes":

- **RMW combinations** (seven addressing modes each): SLO, RLA, SRE, RRA, DCP and
  ISB. They follow the official RMW sequences: read, write back, write
  result; indexed forms always in the long form.
- **SAX and LAX** in four and six modes respectively.
- **Immediate:** ANC (`$0B`/`$2B`), ALR, ARR, SBX and the SBC alias `$EB`.
- **The NOP variants** in implied, immediate, zp, zp,X, abs and abs,X mode
  (they read their operand and take the page-cross cycle).
- **Unstable:** LAS, SHA, SHX, SHY and TAS with the rule "AND (high byte+1)" and
  high-byte replacement on page cross. ANE (magic value `$EE`) and LXA (`$FF`,
  i.e. A = X = operand, as blargg's `instr_test` expects).

The JAM opcodes (`$02`, `$12`, … `$F2`) are still `Illegal` and give
the diagnostic "invalid opcode". The table entries have the field `official`. The assembler
and the invariant test for the 151 official opcodes use only official
entries, so `matnes-asm` still accepts no unofficial mnemonics.

Verification: `test/unofficial_test.cpp` compares all 93 entries with an
independently transcribed table (instruction, mode, cycles, page cross). It
also runs examples with hand-calculated results for each group, cycle counts and
SHx stores. Locally: `nestest` matches the whole log (8,991 instructions,
`--test-mode nestest` now requires a complete log unless it stops at a
JAM) and Blargg's `instr_test-v5` passes 16 of 16 individual tests.

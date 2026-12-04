# Assembler – ASM1 to ASM5

The assembler is part of `matnes_core` and of the headless CMake/CTest build.
ASM1's instructions are complemented by ASM2's two-pass flow for labels,
comments and data directives, and by ASM3's fixed NROM profile and file tool.

## Build your own NROM example

```sh
cmake -S . -B build/core -DMATNES_BUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/core --parallel
build/core/matnes-asm examples/ram-smoke.asm -o build/core/ram-smoke.nes
build/core/matnes-check trace --rom build/core/ram-smoke.nes \
  --instructions 2 --max-cycles 5
```

The last command shows `$C123:A9`, `$C125:85` and `$0010=$42` after five
program cycles. The example is our own synthetic code, marked CC0-1.0; no game
assets are included. All three interrupt vectors are given in the source with `.org` and `.word`.

## C++ API and output

```cpp
std::string matnes::translateAssemblyLine(const std::string line);
matnes::AssemblyImage matnes::assembleProgram(std::istream &stream,
                                             uint16_t origin = 0);
matnes::AssembledMemoryT matnes::assembleCode(std::istream &stream);
```

- `translateAssemblyLine` is the existing, origin-less single-line API. It
  returns **binary bytes**, including any zero bytes. Comments are accepted,
  but labels and directives require a program context via `assembleProgram`.
  Its branch operand remains an already encoded **raw relative byte**, for compatibility.
- `assembleProgram` returns a **sparse 16-bit CPU address image**. `image.bytes`
  is a `std::map<uint16_t,uint8_t>` with only explicitly emitted addresses,
  including explicit zeros. Holes from `.org` are not in the map. `image.labels`
  holds label addresses under upper-case names. No padding, ROM profile,
  reset vector, iNES header or file writing is implied.
- `assembleCode` keeps its existing zero-filled 2048-byte array and origin 0,
  but now uses the same two-pass flow. All emitted addresses must lie in
  `$0000..07FF`; holes in the array are zeros. Branch operands here are **target addresses**,
  not raw offsets, since the program context knows the instruction address.

Errors in mnemonic, syntax, addressing mode, number, labels, branch range or output
throw `std::invalid_argument`. The program APIs report the actual line number and
original source line, even when the error is detected in the second pass. I/O errors give
`std::runtime_error`. No arbitrary half image is returned on error. An unknown
mnemonic/mode must never become NOP, BRK or a silent empty line; actual blank lines
and comment lines, on the other hand, produce no bytes.

## Basic syntax

Mnemonics, hex digits, registers, directives and labels are case-insensitive.
Spaces, tabs and CRLF are accepted between grammar parts, but not inside
a number. Instruction and operand are separated by whitespace. Numbers are `$` followed by
**1–4 contiguous hex digits**. The program APIs (ASM4) also accept
decimal, binary, characters, constants and expressions; see [ASM4](#asm4--language-for-real-programs).
The origin-less single-line API still only accepts hex literals.
Byte operands must also fit in `$00..FF`; no high bits
are truncated.

| Form | Example | Bytes |
|---|---|---|
| Implied | `CLI` | `58` |
| Accumulator, explicit A | `ASL A` | `0A` |
| Immediate | `LDA #$42` | `A9 42` |
| Zero page | `ADC $AB` | `65 AB` |
| Zero page,X | `LDA $20,X` | `B5 20` |
| Zero page,Y | `LDX $20,Y` | `B6 20` |
| Absolute | `ADC $ABCD` | `6D CD AB` |
| Absolute,X | `LDA $1234,X` | `BD 34 12` |
| Absolute,Y | `LDA $1234,Y` | `B9 34 12` |
| (Zero page,X) | `LDA ($20,X)` | `A1 20` |
| (Zero page),Y | `LDA ($20),Y` | `B1 20` |
| Indirect absolute | `JMP ($1234)` | `6C 34 12` |
| Relative raw byte, single-line API only | `BNE $FE` | `D0 FE` |

A numeric memory operand with 1–2 digits selects zero page if the instruction has
that mode. If only the corresponding absolute form exists, that is used: `JMP $20`
becomes `4C 20 00`, `LDA $20,Y` becomes `B9 20 00`. With 3–4 digits absolute is selected
explicitly: `LDA $0020` becomes `AD 20 00`. A missing absolute mode is not silently shrunk,
so `STX $0020,Y` is an error. Immediate and zero-page pointers are judged by the
value limit even with leading zeros. `ASL` without explicit A is rejected.

`;` starts a comment to end of line, also after code or a label.
Comment text is not parsed as instructions or numbers.

## Labels and two passes

A label is written `name:` before an instruction or a directive, or on a
line of its own. One label per line is supported. The name starts with a letter or `_` and
continues with letters, digits or `_`. The label is bound to the current
address **before** the line's instruction/directive. Different names can point to the same
address, but a name must not be defined twice, regardless of case.

An operand or a data value can be a lone label name. Forward and
backward references are supported. The first pass buffers the lines, defines labels,
locks opcode/addressing mode/length and reserves all emitted addresses.
The second pass only resolves values; the length cannot change. No seekable/rewindable
input stream is required.

**All symbolic memory operands select absolute mode**, including backward references
and labels that later turn out to lie in zero page. No implicit relaxation
or explicit symbolic zero-page prefix exists yet. Use a numeric
`$xx` operand when a zero-page-only mode is needed. Symbols in immediate and
`(zp,X)`/`(zp),Y` keep their fixed byte modes and must resolve to `$00..FF`;
otherwise it is an error, not a wider instruction. `JMP (label)` has a word operand.
Explicit `A` is still accumulator for instructions that support it.

Example demonstrating locked lengths:

```asm
LDA target       ; AD 06 00, not A5 06
BNE target       ; D0 01: target - PC after the branch = 6 - 5
.byte $AA
target: NOP      ; address $0006
LDA target       ; AD 06 00 also as a backward reference
```

## Directives

- `.org $xxxx` changes the current address. The argument must be known already in
  the first pass (ASM4: literals, earlier constants and labels, expressions).
  It emits no bytes. An origin that points into already reserved output
  is rejected immediately. Moving back to a still unwritten hole is allowed.
- `.byte value, value, ...` emits at least one byte value. Symbols are checked
  against the byte limit after resolution.
- `.word value, value, ...` emits at least one word value in **little endian**.
  Forward references such as reset/routine addresses can be used.

Empty lists, double/trailing commas, unknown directives and overlapping
output are rejected. Even a partially crossing output range is detected, regardless of whether
earlier bytes are zeros. `$FFFF` is a valid last output address, but a
word/instruction that would continue at `$10000` must not wrap or be truncated.
Labels must also fit in 16 bits.

## Branches in the program APIs

All eight official branch instructions take a **target address** in
`assembleProgram` and `assembleCode`, either a hex literal or a label.
The displacement is computed from the PC after the instruction's two bytes and checked
against **−128…127** before any byte is written. The CPU's 16-bit PC wrap is respected
at the address boundary. The output addresses themselves, however, never wrap.

```asm
.org $C000
again: NOP       ; EA
BNE later        ; D0 02
BEQ again        ; F0 FB (-5 from $C005 to $C000)
later: RTS       ; 60
```

`relativeBranchByte` is the pure `constexpr` rule that the real second
pass uses. Its +127/−128 limits, invalid +128/−129 and PC wrap
are also tested with `static_assert`.

## Verification and scope

`test/assembler_test.cpp` keeps ASM1's **151 unique official encodings**
against a separate hand-written byte reference, not the CPU table as oracle. Its old
expectations that comments were still rejected have been replaced with comments being
accepted. `test/assembler_program_test.cpp` has **13** new cases with independent
bytes and addresses for forward/backward, both branch limits and overruns,
locked word lengths inside zero page, directives, case/comments, duplicates,
unresolved labels, origin/partial overlap, line numbers, 16-bit limit and the RAM API.

```sh
cmake -S . -B build/core -DMATNES_BUILD_GUI=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/core --parallel
ctest --test-dir build/core --output-on-failure
```

- Native CTest **15/15**, also with strict GCC 12.2 and SDK-native Clang with
  `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
- No new production warnings. Existing table/test warnings and the
  mls test macro's unused `this` capture remain; no global suppression.
  `clang-tidy` is not available.
- Emscripten builds the whole web frontend. All **13 C++ suites** pass as
  WASM in Node, including all three assembler suites and booting the CLI's own
  generated example. The CLI itself runs natively, not in the browser.
- CPU/bus/reference tests still use their independent bytes and
  test ROMs, not this assembler as oracle.

## ASM3's fixed iNES profile

`matnes-asm INPUT.asm -o OUTPUT.nes` uses `assembleNrom` and
`buildNromAssembly` from `assembler_rom.h`. The profile is intentionally small:

- iNES 1.0, mapper **0**, **16 KiB PRG** at `$C000..FFFF`.
- **CHR-RAM**: zero CHR-ROM banks and no CHR bytes in the file.
- No trainer, battery or other mapper flags; exactly **16400 bytes**
  including the header. Sparse PRG holes are filled deterministically with `$FF`.
- An omitted first `.org` means `$C000` in this profile only. The general
  `assembleProgram` still keeps the default origin 0.
- All emitted addresses must lie in `$C000..FFFF`. PRG's hardware mirror
  `$8000..BFFF` is not accepted as an alternative output address in this profile.
  Memory operands such as `STA $10` are not affected by this output rule.
- All six vector bytes at `$FFFA..FFFF` must be **explicitly emitted**.
  NMI, reset and IRQ/BRK must point to an explicitly emitted byte in
  `$C000..FFF9`, not to padding, RAM or the vector field itself. This is
  structural validation; it does not prove that the byte sequence is meaningful code.

The example's independent reference is code `A9 42 85 10 4C 27 C1 40` at `$C123`,
vectors `2A C1 23 C1 2A C1` at `$FFFA` and the following 16-byte header:

```text
4E 45 53 1A 01 00 00 00 00 00 00 00 00 00 00 00
```

## File errors and existing output file

The CLI returns exit code **0** on success and **1** for argument, assembler,
profile or I/O errors. The output's parent directory must already exist. An
existing non-regular destination and a destination that is the same file as the
input are rejected, even when `filesystem::equivalent` finds a file alias.

The input is parsed and the whole address image/vectors are validated **before** output.
An exclusively created temporary sibling directory is used to write the complete
ROM via **`saveRom(rom, stream)`**. Write/flush/close are checked; only
then is the file name swapped with a filesystem rename on the same filesystem. An existing
output file is never removed beforehand. If the filesystem does not allow the rename, that is
an error, not a reason to delete the original first. Normal error paths clean up
temporary data. This does not promise fsync durability on power loss or
cleanup after a killed process.

`test/assembler_cli.cmake` runs the **real CLI** as a CTest fixture and
checks header/size/machine code/vectors against fixed bytes. It tests
syntax, branch range, overlap, missing/invalid vectors, wrong address window,
arguments, missing input/parent directory, directory destination, input=output,
preservation of an existing file on error, absence of a half ROM, deterministic
replacement, file names with spaces and cleaned-up temporary directories.
`test/assembler_rom_test.cpp` also tests the profile separately with
hand-written images and `constexpr/static_assert` on the address rule. It reads
the CLI's generated ROM, compares **every byte**, loads it via `loadRom`, boots
`NromMachine` from `$C123` and verifies `$0010=$42` after exactly five ticks.
The CTest fixture dependency makes the CLI run even with `ctest -R assembler_rom`.

For the combined WASM test, `test/assembler_rom_test.cpp` and
`src/assembler_rom.cpp` are added. Define
`MATNES_GENERATED_ROM=\"/assembled-smoke.nes\"` and embed our own file with
`--embed-file build/core/asm-cli-fixture/ram-smoke.nes@/assembled-smoke.nes`.
It is only our own licensed example, not external test data or games.

Broader mapper/ROM formats, macros and other language features are not included.
B1 and the game machine have not been started in this delivery.

## ASM4 – language for real programs

ASM4 builds on the same two-pass assembler (`assembleProgram`, `assembleCode`,
`assembleFile` and `matnes-asm`). Everything from ASM1–ASM3 applies unchanged; only
things that were previously errors (e.g. `.byte $01+2`) have become valid.

**Literals.** `$1F` (1–4 hex digits), `123` (decimal), `%0101_0011` (binary,
at most 16 digits, `_` as separator) and `'A'` (one ASCII character; escapes
`\n \r \t \0 \\ \' \"`). Characters and strings keep their case; names,
mnemonics and registers are still case-insensitive.

**Constants.** `NAME = expression` on its own line (after an optional label). Names and
labels share a namespace; a duplicate is an error. A constant may refer to
later symbols; it is then resolved in the second pass, and circular definitions are
errors. `AssemblyImage::constants` holds the final values.

**Expressions.** `+ - * / & | ^ << >>` with C precedence (`* /` before `+ -` before
`<< >>` before `&` before `^` before `|`), left-associative, parentheses and unary
`-`, `<expression` (low byte) and `>expression` (high byte; the operand must lie in
`0..$FFFF`). Integer division; division by zero is an error. The final value is checked
against the operand's width: no negative values and no silent truncation.
An operand that **starts** with `(` is indirect addressing, as before; write
`LDA 3*(1+2)` instead of `LDA (1+2)*3`. In immediate, however, `#(1+2)*3` is an
ordinary expression.

**Zero page.** A memory operand expression selects zero page only when its value is
known already in the first pass without labels, i.e. built from literals and
constants defined **before** the use, and lies in `$00..FF`. A lone
hex literal follows the ASM2 rule (1–2 digits zero page, 3–4 absolute).
Labels, forward constants and everything else select absolute, so the length never changes
between passes. A constant set to an earlier label
(`POINTER = var`) counts as a constant and can therefore give zero page.

```asm
PTR = $10
LDA PTR          ; A5 10
LDA LATER        ; AD 20 00 (forward constant: absolute)
LATER = $20
LDA #<message    ; A9 lo
LDX #>message    ; A2 hi
```

**Local labels.** `@name:` applies until the next global label; references
`@name` are resolved within the same global label. In `AssemblyImage::labels` they are named
`GLOBAL@NAME` (or `@NAME` before the first global label).

**Directives.**
- `.res N` reserves N bytes without emitting (the hole is filled with `$FF` in the
  NROM profile); `.res N, fill` emits N copies of the fill value.
- `.align N` moves the address to the next multiple of N (1..65536) in the same way,
  with an optional fill value: `.align 256, $00`.
- `.ascii "text"` emits the string's bytes without a terminating zero. `.byte` also takes
  strings: `.byte "Hej", 0`.
- `.include "file"` must stand alone on its line and is read relative to the including
  file. Cycles and nesting deeper than 32 levels are errors.
- `.incbin "file"[, offset[, length]]` emits the file's bytes, relative to the
  including file.
- `.org`, `.res`, `.align` and `.incbin` arguments must be known in the first
  pass (literals, earlier constants or earlier labels).

**Errors** report the file (when the source is a file) and line: `sub/defs.asm: line 2: ...`.
`assembleProgram(stream, origin)` without a path resolves includes relative to the
working directory; `matnes-asm` passes the input file's path.

Tests: `test/assembler_asm4_test.cpp` checks exact bytes for every
construct, include/incbin in temporary directories and error cases; the earlier
ASM1–ASM3 suites run unchanged (two cases that previously required errors for
`$01+2` and `target+1`, and the error message for an unknown `.org`, were updated).

## ASM5 – graphics into the ROM

`matnes-asm IN.asm -o OUT.nes [--nrom 128|256] [--chr TILES.chr] [--mirroring horizontal|vertical] [--symbols OUT.sym]`

- `--nrom 128` (default): 16 KiB PRG at `$C000..FFFF`, like ASM3.
  `--nrom 256`: 32 KiB PRG at `$8000..FFFF`; an omitted first `.org` then means
  `$8000`. Emitted addresses and vector targets must lie within the window.
- **CHR-ROM (8 KiB)** comes either from the program's CHR segment or from
  `--chr FILE` (at most 8192 bytes, padded with `$00`). Both at once is an error.
  Without either, it is CHR-RAM as before.
- `.segment "CHR"` switches to a separate address space `$0000..1FFF` (an `.org`
  there applies to CHR addresses); `.segment "CODE"` switches back and continues
  where the code left off. Labels in the CHR segment get CHR addresses, which gives
  tile numbers with `label / 16`. Holes in CHR-ROM become `$00`. `.incbin` of a
  `.chr` file works in the segment.
- `--mirroring vertical` sets iNES flags 6 bit 0 (default horizontal).
- API: `buildNrom(image, NromLayout{prgKiB, verticalMirroring, chrData})`,
  `nromPrgStart(layout)`; `AssemblyImage::chr` holds the CHR segment.
  `buildNromAssembly(image)` is the unchanged ASM3 profile.

`matnes-png2chr IMAGE.png -o TILES.chr` reads an **indexed PNG** (colour type 3,
bit depth 1/2/4/8) and writes the NES's two-plane format: 16 bytes per 8×8 tile,
first plane 0 (bit 0 of each pixel index) for rows 0–7, then plane 1, with the
leftmost pixel in bit 7. Tiles are read row by row; 128×128 pixels
(16×16 tiles) is a full pattern table, 128×256 both. The width must be a
multiple of 8 and at most 128, the height a multiple of 8, at most 512 tiles, and
**palette indices 0–3** (indices, not RGB, since the index is the NES colour slot).
The decoder (`src/png_indexed.*`) is our own and dependency-free: zlib/deflate with all
block types, all five row filters, CRC and Adler checks; interlaced images
and other colour types are rejected with a clear error.

Tests: `test/chr_test.cpp` (known tile → exactly 16 bytes, all filters and
bit depths, 128×128 with dynamic Huffman, error for five colours, wrong size,
RGB, interlace, CRC, zlib errors), `test/assembler_nrom_test.cpp` (NROM-256,
CHR segment, `--chr` data, conflicts, `.incbin` in CHR) and
`test/asm5_cli.cmake` (PNG → CHR → ROM → `matnes-check frames`). The test images
are generated by `test/png_fixtures.py` (CC0). `examples/tests/chr.asm` shows
the tiles from `examples/tests/chr.png` on screen.

## FME-7 layout for test programs

`matnes-asm IN.asm -o OUT.nes --fme7 PRG_KIB --chr TILES.chr` builds a mapper
69 ROM (iNES 1.0, PRG 16–512 KiB in a power of two):

- `.segment "CODE"` must lie in `$E000..FFFF` and becomes the fixed last
  8 KiB bank. An omitted first `.org` means `$E000`.
- `.segment "BANKn"` (n = 0..63, below the fixed bank) fills bank n.
  The addresses are assembled for the window (`$8000`, `$A000` or `$C000`)
  the code uses. Two windows must not write the same bank offset.
- CHR-ROM is taken from `--chr`, a whole number of 1 KiB banks up to 256 KiB,
  padded with zeros to 8 KiB units.

The board is FME-7, but iNES mapper 69 does not distinguish FME-7 from 5B, so run with
`matnes-check ... --board fme7 --region ntsc|pal`. Example:
`examples/tests/fme7.asm` (TROM fme7).

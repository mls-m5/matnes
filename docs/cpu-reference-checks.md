# A5: independent CPU reference gate

## CLI and protection against false PASS

```sh
matnes-check trace --rom LOCAL/nestest.nes --reference LOCAL/nestest.log \
  --test-mode nestest --max-cycles 100000
matnes-check blargg --rom LOCAL/01-basics.nes --max-cycles 100000000
```

Reference comparison requires an **explicit** `--test-mode nestest`; it cannot be
combined with a smaller `--instructions` count. Normal ROM loading still uses
the reset vector. Only the test mode sets PC=`$C000` and initialises
A/X/Y/P/SP and the absolute CPU cycle from the reference's first line. The opcode is
still fetched from ROM via a side-effect-free peek and compared, never taken from
the reference for execution.

The parser reads the standard log's PC, first opcode byte, A/X/Y/P/SP and decimal
`CYC`. PPU and disassembly columns are ignored. Every instruction boundary is compared;
the first differing field, the line number, the expected/actual line and the last at most 16
instructions are reported. For the official gate, the boundary line before the
first unofficial opcode is also compared, but that opcode is not executed. A reference that ends
before this boundary is **incomplete**, not PASS. This prevents a truncated
log or a small instruction count from masking the rest of nestest.

All modes require `--max-cycles`. The budget is counted after the initial cold start or
test initialisation; a warm reset counts within the budget. TIMEOUT, parser error,
CPU error and reference mismatch give exit code 1, never PASS. Exit code 0 means that
the explicitly selected gate passed, not that a whole NES is correct.

## Blargg's protocol and test board

Since B1, `NromMachine` is a source-compatible alias for the shared
[`Machine`](machine-clock.md). The diagnostics board has mapper 0 and
8 KiB of PRG RAM at `$6000..7FFF`. Neither battery storage, a full PPU/APU nor
other mapper types are implied. PRG RAM survives a warm reset.

The runner uses only peek and first requires the signature **DE B0 61** at
`$6001..3`. Zeros from an unconnected or uninitialised bus are therefore not PASS.
With a valid signature, `$6000` means:

- `$80`: keep running.
- `$81`: keep running for at least 178978 NTSC CPU cycles (at least 100 ms), then request
  a real seven-cycle reset via the CPU. Do not repeat the same request while `$81`
  remains; a new request may come after a different status.
- `$00`: PASS.
- `$01..7F`: test failure; other status codes are also failures, not PASS.

Diagnostic text from `$6004` is read up to the null terminator, at most 4096 bytes, with a clear
truncation marker at the limit. On failure/timeout the most recent
instructions follow as well. The reset delay follows the machine's region: 178978 cycles for NTSC and
166261 for PAL (`--region pal`), i.e. at least 100 ms. Protocol reference: [instr_test-v5 readme](https://github.com/christopherpow/nes-test-roms/blob/95d8f621ae55cee0d09b91519a8989ae0e64753b/instr_test-v5/readme.txt).

## External runs, 2026-12-03

Sources: `christopherpow/nes-test-roms`, commit
`95d8f621ae55cee0d09b91519a8989ae0e64753b`.
All ROMs, logs, upstream sources and built test artifacts are kept locally
under the ignored `build/external/`, **not in Git or public CI**.
No commercial games or external reference data are embedded in the project's tests.

### Real nestest with a separate reference log

`other/nestest.nes` compared against `other/nestest.log`, not against our own assembler
or our own generated log. Result:

- **5003 official instructions matched and completed**.
- Line 5004's start state also matched at PC=`$C6BD`, opcode `$04`.
- Stop before the unofficial opcode, absolute cycle **14579**, i.e. **14572**
  program cycles after the first line's cycle 7. Max budget 100000.
- No mismatch or CPU special fix was needed.

SHA-256:

```text
nestest.nes f67d55fd6b3cf0bad1cc85f1df0d739c65b53e79cecb7fea8f77ec0eadab0004
nestest.log 442c4dd5539c7e88b3fd73c7b732a7eadbd22b47c2cd9e58397ef147f64f6f8f
```

### Blargg instr_test-v5, standalone official NROM tests

All **16** below were built from unchanged upstream sources with
`OFFICIAL_ONLY`, one standalone ROM per source file. All headers were verified as
**mapper 0**, and all gave a valid signature, status `$00` and the text `Passed`.
No multi-test ROM with another mapper was used.

ca65/ld65 from the cc65 tag **V2.19**, Git **5552824** (the tools themselves print
`V2.18 - Git 5552824`). Built from the `instr_test-v5/source` directory:

```sh
ca65 --feature force_range -I common -D OFFICIAL_ONLY -o test.o 02-implied.s
ld65 -C nes.cfg test.o -o 02-implied.nes
```

`force_range` is needed for older upstream literals such as `.word -1` and `adc #-1`;
it is the assembler's modulo encoding, not changed test expectations. The upstream
CHR alignments give warnings about 512-byte alignment. No checksums or
instruction assertions were changed. `OFFICIAL_ONLY` deselects their explicit
unofficial sections. The build instruction was repeated for all 16 source files.

Run with GCC 12.2 Release, a max budget of **100000000 cycles per ROM** and additionally
a 60 s outer process timeout. All finished normally before both limits.

| Test | OFFICIAL_ONLY program cycles | With real PPU (C3) | Published original single, program cycles |
|---|---:|---:|---:|
| 01-basics | 324275 | 507689 | 330200 |
| 02-implied | 2086496 | 2291041 | not run |
| 03-immediate | 1202607 | 1397618 | not run |
| 04-zero_page | 2182822 | 2350603 | not run |
| 05-zp_xy | 4297282 | 4494813 | not run |
| 06-absolute | 2193872 | 2380385 | not run |
| 07-abs_xy | 5740130 | 5894499 | not run |
| 08-ind_x | 2127523 | 2291041 | not run |
| 09-ind_y | 2124064 | 2291040 | not run |
| 10-branches | 1026610 | 1218940 | 1033403 |
| 11-stack | 4677515 | 4852177 | 4682775 |
| 12-jmp_jsr | 316410 | 474419 | 322670 |
| 13-rts | 219057 | 385081 | 223119 |
| 14-rti | 220956 | 385076 | 225084 |
| 15-brk | 536423 | 742445 | 540320 |
| 16-special | 151533 | 358782 | 157793 |

The *With real PPU* column applies since C2/C3, when `matnes-check` and
`Machine(rom)` use `NesPpu` with vblank. The test shell waits for vblank after
reset, and that wait took no time against the earlier counter double. With C3's
vblank suppression (a `$2002` read just before 241:1) the
sync loop sometimes waits one more frame, as on hardware. All 16 still pass;
the difference from column 1 is 165–184 thousand cycles.
nestest is not affected (5003 lines, 14572 cycles).

The eight listed published original single ROMs were also run separately and
passed. The originals 02–09 mix official and unofficial instructions;
the OFFICIAL_ONLY builds above are the acceptance for their official parts. Our own
singles write no file name in the diagnostic text, which the upstream build readme
explains; they still write `Passed` and status 0. No CPU mismatch
or blocker remains for **these** official runs. Unofficial
subtests, `all_instrs` and the multi-test ROM `official_only.nes` have not been passed
or run here.

SHA-256 for the locally built OFFICIAL_ONLY singles, in table order:

```text
01-basics    fe4bc25b6f0073d62d736cf8136cb253e016a5dbda66bcc14e2debae5feccdc1
02-implied   16884a059f5fbfcb7125188fbe088aa680c4c1465561e45ec729fee22ca5cf29
03-immediate 953238b553b8f6e505c07e77607e364ed41389e7ffaaec7111060e0729e591e6
04-zero_page 50bc4290f42f153aeb87d953d331ef0e6ddf8a40a2f5905bf8b66aed05ecf6f2
05-zp_xy     352c22e7a58d38f959b8fb8aa8ae486ec5e38d178bd5155e586b3b1c95101dde
06-absolute  4d86a3b27e408a6b5384aeb90ac3b8c701ab6cf4cb7771f9fa5ec9f775e46d28
07-abs_xy    53bbc8501d989f0fce2040c83084d8331c3f07a5744aafde9082638946496020
08-ind_x     b8f4c7af13cef460753d0e5b87ce1634889480cf7dcc57c8970e0fc12b2b2ff8
09-ind_y     a6b9572baaa5560bd4df7eb43e27a0ba756e177cd3f174556b8e46d30d89c1b0
10-branches  44e9997048bcfeea0578f30dbb5dabae741a29175e14b6037947a608555d53d9
11-stack     8dae56a332dc1f13d8f2834a9b425c8f2c5db35fb4872520053328e18c3f396f
12-jmp_jsr   c06c048be705334a42a109e61c8a46078228fb92ad68380d253304ec7e8e00ad
13-rts       d2be38fa1eb010525b4811c638de071f4eb6e31777858ed26d0c70dd6305b3a8
14-rti       f9fcab39b535da6edbaee06e5aae9ea093b6d112dca1a7355690b9417a211b3f
15-brk       17dbdf476af616d536b74e0490964c2aa9904cbbb4b8241e6d35b728cc9a54bf
16-special   8426e06ad5f4d82a706fc654e77ab61ae265b35ab36c9843e632a63106306307
```

## Interrupt timing (cpu_interrupts_v2, 2026-12-04)

All five `cpu_interrupts_v2` singles pass (1-cli_latency, 2-nmi_and_brk,
3-nmi_and_irq, 4-irq_and_dma, 5-branch_delays_irq), together with
`apu_test` 8/8 and `apu_reset` 6/6. The tests synchronise to the APU's
frame counter (`sync_apu`: `$4017` = 0, a fixed delay, `BIT $4015`) and then
place the frame IRQ at known clocks around NMIs, OAM DMA and branches.

The last missing piece was the IRQ path: the machine raises the CPU's IRQ
input from the APU's level of the previous cycle (`Machine::_apuIrqSeen`),
so the CPU sees an APU IRQ one cycle after the APU sets it, while a `$4015`
read in that cycle already sees the flag. Before, results alternated with
the delay's parity (3) or were one clock early (4, 5). Things that did not
work, for reference: letting `$4015` reads see a flag set later in the same
cycle breaks `apu_test` 4-6; letting the IRQ line see it a cycle early
removes the alternation but lands two clocks off; which `$4017` write
parity gets the 3- or 4-cycle delay makes no difference (the tests
re-synchronise). Mapper IRQs reach the CPU without the extra cycle
(`mmc3_test`). The delayed level is saved at the end of the `MACH`
savestate section; older version-5 states take it from the loaded APU.

## Regression without external data

`test/diagnostics_test.cpp` uses hand-written bytes and a separate hand-written
reference, not the project's assembler. The tests cover every compared field,
explicit start state and first register/cycle, broken/incomplete log,
official prefix boundary, timeout in the middle of a store, history limit, PRG RAM endpoints,
signature/status, error codes, CPU errors, long text, at least 100 ms reset delay,
real warm reset with preserved RAM and a lingering `$81` without a reset storm.
The protocol's pure state rules are tested with `constexpr/static_assert`.
CLI tests require the correct option combinations and reject zero without a signature.

Native CTest: **11/11** in Debug, strict GCC and strict SDK-native Clang.
Flags: `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
No warnings in new/changed production code; known older table/test warnings
and the test macro's unused `this` capture remain. `clang-tidy` is not available.

Emscripten builds the whole web frontend. The **10 C++ suites** run green as
WASM in Node; only our own bundled RAM example is embedded. Extend the command
in [A3](cpu-semantics.md) with `test/cpu_bus_test.cpp`,
`test/diagnostics_test.cpp` and `src/diagnostics.cpp`. External reference ROMs
have only been run natively here, not published or bundled in WASM.

The ASM steps and B1 have not been started. This gate proves official CPU behaviour
for the listed tests, not PPU/APU, DMA or game acceptance.

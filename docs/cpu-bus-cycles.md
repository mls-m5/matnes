# A4: CPU bus cycles and interrupts

## A single production path

`Cpu::tick()` now runs one micro-step of an instruction or a reset/interrupt sequence.
The opcode fetch does only one read and increments PC. The addressing modes share
sequences that end in a read, store or RMW; the ALU functions from A3 are
reused. JSR/RTS, BRK/RTI, stack and branch have their own short sequences.
There is no alternative fast instruction interpreter and no countdown that
replaces real bus cycles. Older direct `constexpr` instruction and
address helpers remain for compatibility with static tests/metadata, but are
not a second execution loop.

Every tick of the 151 official opcodes performs exactly one physical read or
write. Examples:

| Instruction | Bus cycles after the opcode fetch |
|---|---|
| STA absolute | operand low, operand high, **write target** |
| INC absolute | operand low, operand high, read target, write old, write new |
| LDA absolute,X | operand low, operand high, read preliminary address; read corrected address only on page cross |
| STA absolute,X | operand low, operand high, dummy read preliminary address, write corrected address |
| INC absolute,X | operand low, operand high, dummy read, read target, write old, write new |
| Branch not taken | relative operand |
| Branch taken | relative operand, dummy read PC after operand, possible dummy read with corrected low byte but old high byte |

Absolute STA does not read the I/O target. An indexed store, on the other hand, performs the dummy read
that the hardware actually does, even when the preliminary address equals the target.
Zero-page indexing reads the unindexed base during the dummy cycle; `(zp,X)` does this
before the pointer reads. `(zp),Y` uses the same preliminary/corrected page rule
as absolute indexing. Indirect JMP keeps the NMOS wrap at `$xxFF`.

`IBusObserver` can be attached to the CPU with `observeBus()` and sees one transaction
per physical bus access, including internal RAM and dummy accesses. It is optional and
non-owning; the debugger's `peek` and `instructionTrace` report no bus cycles
and never read through a normal I/O read.

## Reset and the trace offset

`start()` is a **cold start**: S is initialised to `$00`, then the same regular
tick path runs seven reset cycles, so S ends at `$FD`. Reset reads PC twice,
reads three stack addresses with decrement and reads `$FFFC/$FFFD`; no stack bytes
are written. `requestReset()` instead requests a warm reset at the next instruction boundary,
preserves registers/RAM and decrements the existing S three times. The reset line's
analog/asynchronous behaviour is not modelled.

A1's instructions/registers and relative program cycles are unchanged, but
reset is now counted in the absolute CPU clock:

```text
CYC:7 PC:$C123:A9 A:00 X:00 Y:00 P:24 SP:FD
CYC:9 PC:$C125:85 A:42 X:00 Y:00 P:24 SP:FD
CYC:12 PC:$C127:4C A:42 X:00 Y:00 P:24 SP:FD
```

`matnes-check --max-cycles` counts program cycles after the cold start; five still means
exactly two completed instructions and `$0010=$42`. The trace/log's
absolute clock is then 12. CTest checks both the offset and the budget.

## IRQ/NMI: input, sampling and bus sequence

`setIrqLine(true)` and `setNmiLine(true)` mean a **logically active** signal;
not a high electrical level on the 6502's active-low pins. IRQ is level-triggered, NMI
edge-latched (false→true); a fall after an NMI edge does not clear the latch.
Inputs are set between tick calls. At the start of the next tick the inputs'
state from the previous cycle is saved: a change in a bus callback during the current
tick cannot affect the same tick's interrupt polling.

Normal instructions poll on the last cycle, before the next opcode fetch. CLI,
SEI and PLP use I from before the instruction; RTI has already restored I
before its poll. Branch polls at the operand cycle and, on a page cross, at the last
fixup cycle, not during the intermediate taken cycle. An IRQ that has already been polled
stays accepted even if the external level falls before entry. A level that
disappears **before** polling, however, leaves no IRQ latch.

NMI has priority over an accepted IRQ. No instruction is interrupted halfway:
its last bus cycle completes first, then the interrupt's seven cycles begin:

1. Read PC, without increment.
2. Read the same PC again.
3. Push PCH.
4. Push PCL.
5. Push P with B=0, bit 5=1.
6. Read the vector's low byte and set I.
7. Read the high byte and set PC.

NMI uses `$FFFA/B`, IRQ `$FFFE/F`. BRK uses the same kind of sequence but
has its opcode fetch on cycle 1, reads/increments the padding byte on cycle 2
and pushes B=1 and the PC after the padding byte. RTI restores the actual flags
and return PC from the stack. An NMI pending before the status push can hijack
the BRK/IRQ vector without changing the B pushed by the respective cause. The vector choice
is locked after that. The sequences themselves do not poll, so at least one instruction in
the handler runs before the next interrupt.

`atInstructionBoundary()` indicates that the next tick can fetch an instruction, not
that an already accepted interrupt is pending. `instructionTrace()` therefore does
not leave a false instruction trace for the interrupt's discarded opcode read.

Reference: [NESdev CPU interrupts](https://www.nesdev.org/wiki/CPU_interrupts),
including branch polling, delayed I, hijacking and tick-by-tick sequences,
and [6502 addressing modes](https://www.nesdev.org/wiki/CPU_addressing_modes)
(checked 2026-12-03). No φ1/φ2 analog model, RDY/DMA or peripheral clock
is included here; the machine's ordering between the CPU bus and peripheral clocks belongs to B1.

## Verification

`test/cpu_bus_test.cpp` uses `mls-unit-test`, a test component for upper
memory and a bus observer that also sees internal RAM traffic. 25 test cases
check:

- all 151 official opcodes: exactly one access every tick and an independent
  reference table's total cycle count;
- exact addresses, directions and values for stores, RMW, index dummy, pointer wrap,
  branch dummy and JSR/RTS;
- seven cold/warm reset reads, IRQ in the middle of STA, NMI latch and priority,
  BRK/RTI, I masking and delayed I, branch polling points,
  IRQ acceptance and early/late NMI hijack;
- that peek/trace are invisible to the physical bus.

All runs have a fixed tick budget. The A1–A3 tests remain.

Result: headless CTest **10/10** in Debug, strict GCC 12.2 and strict
SDK-native Clang, with
`-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
No warnings in changed production code. As before, Clang reports
the mls test macro's unused `this` capture; older table/test warnings remain.
`clang-tidy` is not available.

Emscripten builds the whole web frontend. All **9 C++ suites** run green as
WASM in Node. Use the command in the [A3 document](cpu-semantics.md), with
`test/cpu_bus_test.cpp` added to the test file list; the same embedded RAM ROM and
4 MiB test stack. This is not browser or external test ROM acceptance.

The bus suite's 25 cases also pass GCC ASan+UBSan with leak checking disabled.
The first sanitizer process gave only `AddressSanitizer:DEADLYSIGNAL` without
a usable report; subsequent runs, including verbose and the final
25-case suite, passed.
The first process crash is not explained and does not count as verified
stability for sanitizer startup in this environment.

ASM1 and A5 have not been started; no external ROM suite is assumed passed.

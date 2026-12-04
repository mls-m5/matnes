# A3: ALU, addresses and stack

References: [Obelisk 6502](https://www.nesdev.org/obelisk-6502-guide/reference.html),
[NESdev status flags](https://www.nesdev.org/wiki/Status_flags) and
[CPU addressing modes](https://www.nesdev.org/wiki/CPU_addressing_modes)
(checked 2026-12-03). The NES/2A03 runs binary ADC/SBC even when D is set.

## Changes

- ADC/SBC use shared `constexpr` rules with a wide intermediate result;
  carry is computed before narrowing and overflow from the original operands.
  SBC subtracts `operand + (1-C)`. CMP/CPX/CPY set C for `register >= operand`.
- BIT's Z comes from `A & operand`; N/V from the operand's bit 7/6. LSR's carry
  comes from bit 0 (not OR with one). DEC/DEX/DEY and PLA update N/Z.
  Shift/rotate and increment/decrement make intentional byte wrap explicit.
- Relative operands are interpreted as two's complement from the PC **after** the instruction;
  branch does not read the target memory as an operand. Base/taken/page cross give 2/3/4 cycles.
- Zero-page indexing and both zero-page pointer bytes wrap at `$FF`.
  `(zp),Y` actually adds Y. Indirect targets keep all 16 address bits.
  JMP `($12FF)` fetches the high byte from `$1200`, and sets the actual jump target.
- Indexed reads add the declared page cost dynamically;
  stores/RMW keep their fixed total costs. Address/PC wrap at `$FFFF` is
  explicit also for operand fetch and relative jumps.
- SP is eight bits: push writes `$0100|S` before decrement, pull increments before reading.
  16-bit push is high/low and pull low/high. JSR/RTS and BRK/RTI have correct
  return addresses. PHP/BRK push B=1 and bit 5=1 without changing a live B.
  PLP/RTI ignore these two stack bits; the debugger representation is B=0, bit 5=1.

Older tests that expected reversed SBC borrow or reading back bit 5=0
have been corrected, not removed.

## Tests

`test/cpu_semantics_test.cpp` uses `mls-unit-test` and hand-written bytes,
not the assembler. The same helper functions that the CPU uses have `static_assert`
for ALU limits, two's complement, wrap and stack. The runtime oracle checks
all 256×256×2 inputs for **both** ADC and SBC with integer arithmetic and signed
range checks (131072 combinations per operation).

16 test cases additionally cover real tick programs for ALU flags with D=1,
all compare registers, BIT, shifts/rotates, N/Z on increment/decrement,
zero-page read/write wrap, indirect pointers, page cost versus fixed store/RMW cost,
indirect JMP, all eight branch conditions, 16-bit fetch/address wrap,
stack wrap, PHP/PLP, JSR→RTS and BRK→RTI with controlled vectors and actual
stack bytes. All tick runs are bounded. A1's `$42` trace is unchanged.

### Verified in the environment

- C++20, headless GCC 12.2 Debug/strict: CTest **9/9**.
- C++20, native Clang from `/pis/tools/emsdk/upstream/bin/clang++`, same
  strict flags: CTest **9/9**.
- Flags: `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow`.
  No warning in changed CPU code or the new test's own expressions. Older
  table/test warnings remain. Clang also reports the test library's
  `TEST_CASE` macro capturing an unused `this`; no global suppression is introduced.
  `clang-tidy` is not available.
- The Emscripten CMake build of the whole web frontend and core succeeds. The eight pure
  C++ test suites run as WASM in Node: **8/8 suites passed**, including
  A1/A2, all A3 tests and ScreenFrames. This is not a browser test.

The WASM test command (from the project root, with emsdk in PATH):

```sh
emcmake cmake -S . -B build/wasm -DMATNES_BUILD_GUI=OFF \
  -DBUILD_TESTING=OFF -DCMAKE_BUILD_TYPE=Debug
cmake --build build/wasm --parallel
em++ -std=c++20 -fexceptions -sENVIRONMENT=node -sEXIT_RUNTIME=1 \
  -sSTACK_SIZE=4194304 -Isrc \
  -DMATNES_EXAMPLE_ROM='"web/examples/ram-smoke.nes"' \
  --embed-file web/examples/ram-smoke.nes \
  test/cpu_semantics_test.cpp test/opcode_test.cpp test/instruction_test.cpp \
  test/cpu_tick_test.cpp test/cpu_register_test.cpp test/screen_frames_test.cpp \
  test/trace_test.cpp test/nrom_test.cpp test/mls-unit-test/test_main.cpp \
  src/cpu.cpp src/machine.cpp src/cartridge.cpp src/loadnes.cpp src/screen_frames.cpp \
  -o build/wasm/core-tests.cjs
node build/wasm/core-tests.cjs
```

The test stack is larger because existing ScreenFrames tests place large
picture buffers on the stack; only our own licensed RAM example is embedded.
Emscripten warns about an existing missing final return in
`instruction-lookup.h::getInstructionEnum(const char*)`; the function is not used
by these tick tests and is not changed here.

## Historical scope at A3

The following described the state at A3. This work has now been done in
[A4's bus and interrupt model](cpu-bus-cycles.md).

A correct **total** cycle count does not prove bus cycle placement. The CPU still performs
the instruction's effects on the first tick and then counts down.
Address functions for stores/RMW can still read I/O unnecessarily; dummy reads,
RMW's two writes, the reset sequence, IRQ/NMI sampling and interrupt cycles remain.
No hardware IRQ/NMI or DMA has been added in A3.
